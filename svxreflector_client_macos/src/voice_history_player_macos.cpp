#include "voice_history_player.hpp"
#include "voice_history_reader.hpp"
#include "voice_history_audioqueue_eos.hpp"
#include "voice_history_playback_progress.hpp"
#include <AudioToolbox/AudioToolbox.h>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

namespace voice_history_detail {
class MacOSPlayer final : public Player {
 enum class State { Free, Decoding, InFlight };
 struct Buffer { AudioQueueBufferRef aq=nullptr; State state=State::Free; };
 mutable std::mutex m; std::mutex operation,queueOps; std::condition_variable cv; AudioQueueRef queue=nullptr; std::array<Buffer,4> buffers; OggOpusReader reader; std::thread worker; std::string lastError; std::function<void()> callback; double speed=1; bool stopping=true,paused=false,finished=false,started=false,terminalNotified=false; std::atomic<bool> outputMuted{false}; size_t outstanding=0; std::uint64_t queuedSamples=0,completedSamples=0;
 static void output(void*ctx,AudioQueueRef,AudioQueueBufferRef aq){auto*self=static_cast<MacOSPlayer*>(ctx);{std::lock_guard<std::mutex>g(self->m);for(auto&b:self->buffers)if(b.aq==aq){b.state=State::Free;if(self->outstanding)--self->outstanding;self->completedSamples+=aq->mAudioDataByteSize/sizeof(int16_t);break;}}self->cv.notify_all();}
 void fail(const std::string&text){std::function<void()>done;{std::lock_guard<std::mutex>g(m);if(stopping||terminalNotified)return;lastError=text;stopping=true;terminalNotified=true;done=std::move(callback);cv.notify_all();}if(done)done();}
 bool setQueueRate(double value){if(!queue)return true;OSStatus s;{std::lock_guard<std::mutex>queueLock(queueOps);s=AudioQueueSetParameter(queue,kAudioQueueParam_PlayRate,Float32(value));}if(s!=noErr){std::lock_guard<std::mutex>g(m);lastError="AudioQueue PlayRate setting failed ("+std::to_string(s)+")";return false;}return true;}
 void applyQueueMute() noexcept { if(queue){std::lock_guard<std::mutex>queueLock(queueOps);(void)AudioQueueSetParameter(queue,kAudioQueueParam_Volume,outputMuted.load(std::memory_order_acquire)?0.0f:1.0f);}}
 void shutdown(){{std::lock_guard<std::mutex>queueLock(queueOps);{std::lock_guard<std::mutex>g(m);stopping=true;cv.notify_all();}if(queue)AudioQueueStop(queue,true);}if(worker.joinable())worker.join();if(queue){AudioQueueDispose(queue,true);queue=nullptr;}for(auto&b:buffers){b.aq=nullptr;b.state=State::Free;}}
 void run(){
  PlaybackProgress progress;
  for(;;){Buffer*b=nullptr;{std::unique_lock<std::mutex>lk(m);if(paused){progress.reset();cv.wait(lk,[&]{return stopping||!paused;});}if(stopping)return;while(!stopping&&!paused){bool free=false;for(const auto&x:buffers)if(x.aq&&x.state==State::Free){free=true;break;}if(free)break;cv.wait_for(lk,std::chrono::milliseconds(100));if(progress.update(completedSamples,!paused,PlaybackProgress::Clock::now())){lk.unlock();fail("AudioQueue output made no progress for 5000 ms");return;}}if(stopping)return;if(paused){progress.reset();continue;}for(auto&x:buffers)if(x.aq&&x.state==State::Free){x.state=State::Decoding;b=&x;break;}}
   if(!b)continue;std::vector<int16_t>pcm;bool eos=false;std::string e;if(!reader.read(pcm,4800,eos,e)){fail(e);return;}
   if(!pcm.empty()){memcpy(b->aq->mAudioData,pcm.data(),pcm.size()*sizeof(int16_t));b->aq->mAudioDataByteSize=UInt32(pcm.size()*sizeof(int16_t));{std::lock_guard<std::mutex>g(m);if(stopping){b->state=State::Free;return;}b->state=State::InFlight;++outstanding;queuedSamples+=pcm.size();}
    OSStatus s;{std::lock_guard<std::mutex>queueLock(queueOps);bool cancel;{std::lock_guard<std::mutex>g(m);cancel=stopping;}s=cancel?kAudioQueueErr_InvalidRunState:AudioQueueEnqueueBuffer(queue,b->aq,0,nullptr);}if(s!=noErr){bool cancelled;{std::lock_guard<std::mutex>g(m);b->state=State::Free;if(outstanding)--outstanding;cancelled=stopping;}if(!cancelled)fail("AudioQueueEnqueueBuffer failed ("+std::to_string(s)+")");return;}
    bool start=false;{std::lock_guard<std::mutex>queueLock(queueOps);{std::lock_guard<std::mutex>g(m);if(queue&&!paused&&!stopping&&!started){started=true;start=true;}}if(start)s=AudioQueueStart(queue,nullptr);}if(start&&s!=noErr){{std::lock_guard<std::mutex>g(m);started=false;}fail("AudioQueueStart failed ("+std::to_string(s)+")");return;}
   }
   if(eos){std::unique_lock<std::mutex>lk(m);if(stopping)return;if(shouldCompleteWithoutAudioQueue(eos,queuedSamples)){ std::function<void()>done;finished=true;stopping=true;terminalNotified=true;done=std::move(callback);lk.unlock();if(done)done();return;}while(!stopping&&outstanding!=0){cv.wait_for(lk,std::chrono::milliseconds(100));if(progress.update(completedSamples,!paused,PlaybackProgress::Clock::now())){lk.unlock();fail("AudioQueue drain made no progress for 5000 ms");return;}if(paused)progress.reset();}if(stopping)return;lk.unlock();OSStatus s;{std::lock_guard<std::mutex>queueLock(queueOps);s=AudioQueueStop(queue,false);}if(s!=noErr){fail("AudioQueue drain stop failed ("+std::to_string(s)+")");return;}bool running=true;auto drainProgress=PlaybackProgress::Clock::now();while(running){bool isPaused=false,cancelled=false;{std::lock_guard<std::mutex>g(m);isPaused=paused;cancelled=stopping;}if(cancelled)return;const auto now=PlaybackProgress::Clock::now();if(isPaused)drainProgress=now;else if(now-drainProgress>=PlaybackProgress::kStallLimit){fail("AudioQueue did not stop after drain within 5000 ms");return;}OSStatus queryStatus=noErr;const bool queried=queryAudioQueueIsRunning([&](UInt32* value,UInt32* size){queryStatus=AudioQueueGetProperty(queue,kAudioQueueProperty_IsRunning,value,size);return queryStatus;},running);if(!queried){fail("AudioQueue running-state query failed ("+std::to_string(queryStatus)+")");return;}if(running)std::this_thread::sleep_for(std::chrono::milliseconds(10));}
    std::function<void()>done;{std::lock_guard<std::mutex>g(m);if(!stopping){finished=true;terminalNotified=true;done=std::move(callback);stopping=true;}}bool notified=false;notifyAudioQueueEosOnce(true,false,notified,[&]{if(done)done();});return;}
  }
 }
 public:
 ~MacOSPlayer()override{stop();}
 bool open(const std::string&path,double rate,std::function<void()>done,std::string&error)override{std::lock_guard<std::mutex>serial(operation);shutdown();if(rate!=.75&&rate!=1&&rate!=1.5&&rate!=2){error="Unsupported playback speed";return false;}if(!reader.open(path,error)){std::lock_guard<std::mutex>g(m);lastError=error;return false;}AudioStreamBasicDescription f{};f.mSampleRate=48000;f.mFormatID=kAudioFormatLinearPCM;f.mFormatFlags=kAudioFormatFlagIsSignedInteger|kAudioFormatFlagIsPacked;f.mBytesPerPacket=2;f.mFramesPerPacket=1;f.mBytesPerFrame=2;f.mChannelsPerFrame=1;f.mBitsPerChannel=16;OSStatus s=AudioQueueNewOutput(&f,output,this,nullptr,nullptr,0,&queue);if(s!=noErr){error="AudioQueueNewOutput failed ("+std::to_string(s)+")";return false;}
  UInt32 enable=1,algorithm=kAudioQueueTimePitchAlgorithm_TimeDomain;s=AudioQueueSetProperty(queue,kAudioQueueProperty_EnableTimePitch,&enable,sizeof(enable));if(s==noErr)s=AudioQueueSetProperty(queue,kAudioQueueProperty_TimePitchAlgorithm,&algorithm,sizeof(algorithm));if(s!=noErr){error="AudioQueue TimePitch setup failed ("+std::to_string(s)+")";shutdown();return false;}applyQueueMute();
  for(auto&b:buffers){s=AudioQueueAllocateBuffer(queue,9600,&b.aq);if(s!=noErr){error="AudioQueueAllocateBuffer failed ("+std::to_string(s)+")";shutdown();return false;}b.state=State::Free;}
  {std::lock_guard<std::mutex>g(m);speed=rate;lastError.clear();callback=std::move(done);stopping=false;paused=false;finished=false;started=false;terminalNotified=false;outstanding=0;queuedSamples=0;completedSamples=0;}if(!setQueueRate(rate)){{std::lock_guard<std::mutex>g(m);error=lastError;}shutdown();return false;}try{worker=std::thread(&MacOSPlayer::run,this);}catch(...){error="Cannot start playback worker";shutdown();return false;}cv.notify_all();return true;}
 void resume()override{std::unique_lock<std::mutex>serial(operation);OSStatus s=noErr;bool shouldStart=false;{std::lock_guard<std::mutex>queueLock(queueOps);{std::lock_guard<std::mutex>g(m);if(stopping||!queue)return;paused=false;shouldStart=started||outstanding>0;if(shouldStart)started=true;}if(shouldStart)s=AudioQueueStart(queue,nullptr);}cv.notify_all();serial.unlock();if(s!=noErr)fail("AudioQueueStart on resume failed ("+std::to_string(s)+")");}
 void pause()override{std::unique_lock<std::mutex>serial(operation);OSStatus s=noErr;bool active=false;{std::lock_guard<std::mutex>queueLock(queueOps);{std::lock_guard<std::mutex>g(m);if(stopping||!queue)return;paused=true;active=started;}if(active)s=AudioQueuePause(queue);}serial.unlock();if(s!=noErr)fail("AudioQueuePause failed ("+std::to_string(s)+")");}
 void stop()override{std::lock_guard<std::mutex>serial(operation);shutdown();std::lock_guard<std::mutex>g(m);callback={};lastError.clear();finished=false;paused=false;started=false;outstanding=0;}
 void setOutputMuted(bool muted) override { std::lock_guard<std::mutex>serial(operation);outputMuted.store(muted,std::memory_order_release);applyQueueMute(); }
 bool setSpeed(double rate)override{if(rate!=.75&&rate!=1&&rate!=1.5&&rate!=2)return false;std::lock_guard<std::mutex>serial(operation);{std::lock_guard<std::mutex>g(m);speed=rate;if(stopping)return true;}return setQueueRate(rate);}
 bool pollFinished()override{std::lock_guard<std::mutex>g(m);bool result=finished;finished=false;return result;}
 std::string error()const override{std::lock_guard<std::mutex>g(m);return lastError;}
};
std::unique_ptr<Player>createPlayer(){return std::make_unique<MacOSPlayer>();}
}
