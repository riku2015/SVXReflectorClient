#include "voice_history_reader.hpp"
#include <opus.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <limits>

namespace voice_history_detail {
namespace {
uint32_t le32(const unsigned char* p){return uint32_t(p[0])|(uint32_t(p[1])<<8)|(uint32_t(p[2])<<16)|(uint32_t(p[3])<<24);}
uint64_t le64(const unsigned char* p){return uint64_t(le32(p))|(uint64_t(le32(p+4))<<32);}
uint32_t crc(const unsigned char*p,size_t n){uint32_t c=0;for(size_t i=0;i<n;++i){c^=uint32_t(p[i])<<24;for(int b=0;b<8;++b)c=(c&0x80000000u)?(c<<1)^0x04c11db7u:c<<1;}return c;}
}
struct OggOpusReader::Impl {
 FILE*f=nullptr;OpusDecoder*dec=nullptr;std::vector<unsigned char> assembling;std::vector<std::vector<unsigned char>> packets;size_t packetAt=0;
 std::vector<int16_t> pending,held;size_t pendingAt=0;uint32_t serial=0,sequence=0;bool queuedEos=false;int preskip=0,initialPreskip=0;bool first=true,eos=false,eof=false;uint64_t granule=0,totalOutput=0,finalLimit=UINT64_MAX;std::string failure;
 ~Impl(){if(f)fclose(f);if(dec)opus_decoder_destroy(dec);}
 bool fail(std::string&e,const char*s){failure=s;e=failure;return false;}
 bool next(std::vector<unsigned char>&out,bool&isEos,std::string&e){out.clear();isEos=false;
  if(packetAt<packets.size()){out=std::move(packets[packetAt++]);bool last=packetAt==packets.size();isEos=queuedEos&&last;if(last){packets.clear();packetAt=0;queuedEos=false;}return true;}
  while(!eos){unsigned char h[27];if(fread(h,1,sizeof(h),f)!=sizeof(h))return fail(e,"Truncated Ogg page header");if(memcmp(h,"OggS",4)||h[4]!=0)return fail(e,"Invalid Ogg capture/version");unsigned n=h[26];std::vector<unsigned char>lace(n);if(fread(lace.data(),1,n,f)!=n)return fail(e,"Truncated Ogg lacing table");uint32_t s=le32(h+14),q=le32(h+18),stored=le32(h+22);if(first){serial=s;sequence=q;first=false;}if(s!=serial||q!=sequence++)return fail(e,"Ogg stream sequence/serial mismatch");bool continued=(h[5]&1)!=0;if(continued!=!assembling.empty())return fail(e,"Invalid continued Ogg packet");size_t size=0;for(auto z:lace)size+=z;if(size>65025)return fail(e,"Ogg page too large");std::vector<unsigned char>body(size);if(fread(body.data(),1,size,f)!=size)return fail(e,"Truncated Ogg page payload");std::vector<unsigned char>page(h,h+27);page.insert(page.end(),lace.begin(),lace.end());page.insert(page.end(),body.begin(),body.end());memset(page.data()+22,0,4);if(crc(page.data(),page.size())!=stored)return fail(e,"Ogg page CRC mismatch");
   uint64_t gp=le64(h+6);bool pageEos=(h[5]&4)!=0;if(gp!=UINT64_MAX)granule=gp;size_t at=0;for(unsigned char z:lace){if(assembling.size()+z>1275)return fail(e,"Opus packet exceeds size limit");assembling.insert(assembling.end(),body.begin()+at,body.begin()+at+z);at+=z;if(z<255){packets.push_back(std::move(assembling));assembling.clear();}}
   if(pageEos){if(!assembling.empty())return fail(e,"EOS page ends with incomplete packet");eos=true;}queuedEos=pageEos;
   if(!packets.empty()){out=std::move(packets[0]);packetAt=1;bool last=packetAt==packets.size();isEos=pageEos&&last;if(last){packets.clear();packetAt=0;queuedEos=false;}return true;}
   if(pageEos){isEos=true;return true;}
  }
  isEos=true;return true;
 }
};
OggOpusReader::OggOpusReader():impl_(new Impl){}OggOpusReader::~OggOpusReader()=default;OggOpusReader::OggOpusReader(OggOpusReader&&)noexcept=default;OggOpusReader& OggOpusReader::operator=(OggOpusReader&&)noexcept=default;
bool OggOpusReader::open(const std::string&path,std::string&error){impl_.reset(new Impl);auto&x=*impl_;x.f=fopen(path.c_str(),"rb");if(!x.f){error="Cannot open Ogg/Opus file";return false;}std::vector<unsigned char>p;bool end=false;if(!x.next(p,end,error)||p.size()<19||memcmp(p.data(),"OpusHead",8)||p[8]!=1||p[9]!=1)return x.fail(error,"Invalid or non-mono OpusHead");x.preskip=p[10]|(p[11]<<8);if(x.preskip>5760)return x.fail(error,"Invalid Opus pre-skip");x.initialPreskip=x.preskip;int oe=0;x.dec=opus_decoder_create(48000,1,&oe);if(!x.dec||oe!=OPUS_OK)return x.fail(error,"Cannot create Opus decoder");if(!x.next(p,end,error)||p.size()<16||memcmp(p.data(),"OpusTags",8))return x.fail(error,"Missing or invalid OpusTags");uint32_t vl=le32(p.data()+8);if(vl>p.size()-16)return x.fail(error,"Invalid OpusTags vendor length");size_t at=12+vl;if(at+4>p.size())return x.fail(error,"Invalid OpusTags comments");uint32_t count=le32(p.data()+at);at+=4;if(count>10000)return x.fail(error,"Too many OpusTags comments");for(uint32_t i=0;i<count;++i){if(at+4>p.size())return x.fail(error,"Truncated OpusTags");uint32_t z=le32(p.data()+at);at+=4;if(z>p.size()-at)return x.fail(error,"Truncated OpusTags comment");at+=z;}return true;}
bool OggOpusReader::read(std::vector<int16_t>&pcm,size_t max,bool&finished,std::string&error){auto&x=*impl_;pcm.clear();finished=false;if(!x.failure.empty()){error=x.failure;return false;}if(max==0)return true;
 while(pcm.size()<max){if(x.pendingAt<x.pending.size()){size_t available=x.pending.size()-x.pendingAt;size_t take=std::min(available,max-pcm.size());pcm.insert(pcm.end(),x.pending.begin()+x.pendingAt,x.pending.begin()+x.pendingAt+take);x.pendingAt+=take;x.totalOutput+=take;if(x.pendingAt==x.pending.size()){x.pending.clear();x.pendingAt=0;}continue;}
  if(x.eof)break;std::vector<unsigned char>packet;bool packetEos=false;if(!x.next(packet,packetEos,error))return false;if(packetEos){x.eof=true;x.finalLimit=x.granule>uint64_t(x.initialPreskip)?x.granule-uint64_t(x.initialPreskip):0;}
  if(!packet.empty()){std::array<int16_t,5760>decoded{};int n=opus_decode(x.dec,packet.data(),int(packet.size()),decoded.data(),int(decoded.size()),0);if(n<0)return x.fail(error,"Opus packet decode failed");int skip=std::min(x.preskip,n);x.preskip-=skip;if(!x.held.empty()){x.pending.swap(x.held);x.pendingAt=0;}if(size_t(n)>size_t(skip))x.held.assign(decoded.begin()+skip,decoded.begin()+n);}
  if(x.eof){uint64_t allowance=x.finalLimit>x.totalOutput+x.pending.size()?x.finalLimit-x.totalOutput-x.pending.size():0;if(x.held.size()>allowance)x.held.resize(size_t(allowance));x.pending.insert(x.pending.end(),x.held.begin(),x.held.end());x.held.clear();}
 }
 finished=x.eof&&x.pending.empty()&&x.held.empty();return true;
}
}
