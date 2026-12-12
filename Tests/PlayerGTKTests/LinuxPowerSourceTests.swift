import Foundation
import Testing
import PlayerEngine
import PlayerPresentation
@testable import PlayerGTK

struct LinuxPowerSourceTests {
    /// What UPower would report: nil while it is unavailable.
    private final class Reading {
        var onBattery: Bool?
        init(_ onBattery: Bool?) { self.onBattery = onBattery }
    }

    private func source(_ reading: Reading) -> (LinuxPowerSource, () -> Int) {
        let source = LinuxPowerSource(readOnBattery: { reading.onBattery })
        var changes = 0
        source.onChange = { changes += 1 }
        return (source, { changes })
    }

    @Test func onBatteryIsNotACPowerAndAFlipIsReportedOnce() {
        let reading = Reading(true)
        let (source, changes) = source(reading)
        #expect(!source.isOnACPower)
        reading.onBattery = false
        source.refresh()
        #expect(source.isOnACPower)
        #expect(changes() == 1)
    }

    @Test func anUnchangedValueIsNotReported() {
        let reading = Reading(false)
        let (source, changes) = source(reading)
        source.refresh()
        source.refresh()
        #expect(source.isOnACPower)
        #expect(changes() == 0)
    }

    @Test func startingOnBatteryReachesListenersOnceUPowerIsReady() {
        let reading = Reading(nil)
        let (source, changes) = source(reading)
        #expect(source.isOnACPower)
        reading.onBattery = true
        source.proxyReady(nil)
        #expect(!source.isOnACPower)
        #expect(changes() == 1)
    }

    @Test func withoutUPowerItReportsACPower() {
        let (source, changes) = source(Reading(nil))
        #expect(source.isOnACPower)
        source.proxyReady(nil)
        source.refresh()
        #expect(source.isOnACPower)
        #expect(changes() == 0)
    }

    @Test func unpluggingInAutomaticModeSwitchesToEfficientAndShowsIt() throws {
        let reading = Reading(false)
        let power = LinuxPowerSource(readOnBattery: { reading.onBattery })
        let player = try LoadedPlayer(powerSource: power)
        player.settings.videoRenderingQuality = .automatic
        #expect(player.engine.renderingQuality == .highQuality)
        #expect(player.model.indicator == nil)

        reading.onBattery = true
        power.refresh()

        #expect(player.engine.renderingQuality == .efficient)
        #expect(player.model.indicator?.text == VideoRenderingQuality.efficient.title)
    }

    /// On llvmpipe the profile stays Efficient, so plugging in or unplugging announces nothing.
    @Test func onSoftwareRenderingThePowerSourceNeitherSwitchesNorAnnouncesQuality() throws {
        let reading = Reading(true)
        let power = LinuxPowerSource(readOnBattery: { reading.onBattery })
        let player = try LoadedPlayer(powerSource: power, softwareRendering: true)
        player.settings.videoRenderingQuality = .automatic
        #expect(player.engine.renderingQuality == .efficient)

        reading.onBattery = false
        power.refresh()

        #expect(player.engine.renderingQuality == .efficient)
        #expect(player.model.indicator == nil)
    }
}
