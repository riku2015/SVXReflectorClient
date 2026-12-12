import Foundation

@main
enum MeterPresentationOfflineTests {
    static func main() {
        var policy = IOSMeterPresentationPolicy()
        precondition(policy.presentation.rmsDBFS == -60 && policy.presentation.peakDBFS == -60)
        let loud = policy.update(direction: .rx, epoch: 1, rmsDBFS: -8, peakDBFS: -3,
                                 clipped: false, nowMs: 1_000)
        precondition(loud.rmsDBFS == -8 && loud.peakDBFS == -3)

        let lower = policy.update(direction: .rx, epoch: 1, rmsDBFS: -20, peakDBFS: -12,
                                  clipped: false, nowMs: 1_500)
        precondition(lower.rmsDBFS == -20 && lower.peakDBFS == -3)
        let staleIdle = policy.update(direction: .idle, epoch: 1, rmsDBFS: -2, peakDBFS: 0,
                                      clipped: true, nowMs: 1_600)
        precondition(staleIdle.rmsDBFS == -60 && staleIdle.peakDBFS == -3 && !staleIdle.clipped)
        let held = policy.update(direction: .idle, epoch: 1, rmsDBFS: -1, peakDBFS: 0,
                                 clipped: true, nowMs: 2_999)
        precondition(held.rmsDBFS == -60 && held.peakDBFS == -3)
        let expired = policy.update(direction: .idle, epoch: 1, rmsDBFS: -1, peakDBFS: 0,
                                    clipped: true, nowMs: 3_000)
        precondition(expired.rmsDBFS == -60 && expired.peakDBFS == -60)

        let newRX = policy.update(direction: .rx, epoch: 2, rmsDBFS: -10, peakDBFS: -7,
                                  clipped: false, nowMs: 3_100)
        precondition(newRX.rmsDBFS == -10 && newRX.peakDBFS == -7)
        let switchedTX = policy.update(direction: .tx, epoch: 2, rmsDBFS: -5, peakDBFS: -2,
                                       clipped: true, nowMs: 3_200)
        precondition(switchedTX.rmsDBFS == -5 && switchedTX.peakDBFS == -2 && switchedTX.clipped)
        let newSession = policy.update(direction: .tx, epoch: 3, rmsDBFS: -30, peakDBFS: -25,
                                       clipped: false, nowMs: 3_300)
        precondition(newSession.rmsDBFS == -30 && newSession.peakDBFS == -25 && !newSession.clipped)
        let rawFloor = policy.update(direction: .tx, epoch: 3, rmsDBFS: -120, peakDBFS: -120,
                                     clipped: false, nowMs: 3_400)
        precondition(rawFloor.rmsDBFS == -60 && rawFloor.peakDBFS == -25)
        print("Meter presentation offline tests passed")
    }
}
