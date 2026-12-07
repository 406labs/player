import Foundation
import PlayerPresentation

func hudVisibilityChecks() -> [String: Bool] {
    var time: TimeInterval = 0
    var notified: Double = -1
    let hud = HUDVisibility(scheduler: nil, now: { time }, reduceMotion: { false })
    hud.onChange = { notified = $0 }
    hud.setVisible(true)
    var checks = ["hudRevealStartsAtHiddenPresentation": hud.progress == 0 && hud.isVisible]
    time = 0.1; hud.advance()
    checks["hudTweenHasIntermediateProgress"] = abs(hud.progress - 0.5) < 0.001 && notified == hud.progress
    hud.setVisible(false)
    checks["hudReversalDoesNotJump"] = abs(hud.progress - 0.5) < 0.001 && !hud.isVisible
    time = 0.2; hud.advance()
    checks["hudReversalHeadsTowardHidden"] = abs(hud.progress - 0.25) < 0.001
    hud.setVisible(false)
    time = 0.31; hud.advance()
    checks["repeatedHideDoesNotRestartTween"] = hud.progress == 0 && notified == 0
    hud.setVisible(true)
    time = 0.52; hud.advance()
    checks["hudTweenFinishesExactlyVisible"] = hud.progress == 1 && notified == 1
    hud.setVisible(false, animated: false)
    checks["hudTeardownFinishesImmediately"] = hud.progress == 0 && !hud.isVisible
    let reduced = HUDVisibility(scheduler: nil, reduceMotion: { true })
    reduced.setVisible(true)
    checks["hudRespectsReduceMotionOnReveal"] = reduced.progress == 1
    reduced.setVisible(false)
    checks["hudRespectsReduceMotionOnHide"] = reduced.progress == 0
    return checks
}
