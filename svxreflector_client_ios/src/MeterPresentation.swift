import Foundation

enum IOSMeterDirection: Equatable {
    case rx
    case tx
    case idle
}

struct IOSMeterPresentation: Equatable {
    let rmsDBFS: Double
    let peakDBFS: Double
    let clipped: Bool
}

struct IOSMeterPresentationPolicy {
    private(set) var presentation = IOSMeterPresentation(rmsDBFS: -60, peakDBFS: -60, clipped: false)
    private var direction: IOSMeterDirection = .idle
    private var epoch: UInt64 = 0
    private var peakHoldUntilMs: Int64 = 0

    mutating func update(direction newDirection: IOSMeterDirection,
                         epoch newEpoch: UInt64,
                         rmsDBFS: Double,
                         peakDBFS: Double,
                         clipped: Bool,
                         nowMs: Int64) -> IOSMeterPresentation {
        if newEpoch != epoch || (newDirection != direction && newDirection != .idle) {
            peakHoldUntilMs = 0
            presentation = IOSMeterPresentation(rmsDBFS: -60, peakDBFS: -60, clipped: false)
        }
        direction = newDirection
        epoch = newEpoch

        guard newDirection != .idle else {
            let heldPeak = nowMs < peakHoldUntilMs ? presentation.peakDBFS : -60
            if heldPeak == -60 { peakHoldUntilMs = 0 }
            presentation = IOSMeterPresentation(rmsDBFS: -60, peakDBFS: heldPeak, clipped: false)
            return presentation
        }

        let safeRMS = max(-60, min(0, rmsDBFS))
        let safePeak = max(-60, min(0, peakDBFS))
        if safePeak > presentation.peakDBFS {
            presentation = IOSMeterPresentation(rmsDBFS: safeRMS, peakDBFS: safePeak, clipped: clipped)
            peakHoldUntilMs = nowMs + 2_000
        } else {
            presentation = IOSMeterPresentation(rmsDBFS: safeRMS,
                                                peakDBFS: nowMs < peakHoldUntilMs ? presentation.peakDBFS : safePeak,
                                                clipped: clipped)
            if nowMs >= peakHoldUntilMs { peakHoldUntilMs = 0 }
        }
        return presentation
    }
}
