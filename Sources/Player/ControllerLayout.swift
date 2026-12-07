import SwiftUI
import PlayerPresentation

enum ControllerArrangement: String, Codable, CaseIterable {
    case inline, timelineAbove
    var title: String { self == .inline ? "Inline" : "Timeline above" }
}

enum ControllerSize: String, Codable, CaseIterable {
    case small, regular, large
    var title: String { rawValue.capitalized }
    var button: CGFloat { self == .small ? 28 : self == .large ? 40 : 32 }
    var icon: CGFloat { self == .small ? 12 : self == .large ? 18 : 14 }
    var play: CGFloat { button + 6 }
}

enum ControllerTimeDisplay: String, Codable, CaseIterable {
    case duration, remaining, elapsed, hidden
    var title: String {
        switch self {
        case .duration: return "Elapsed + duration"
        case .remaining: return "Elapsed + remaining"
        case .elapsed: return "Elapsed only"
        case .hidden: return "Hidden"
        }
    }
}

enum ControllerButton: String, Codable, CaseIterable {
    case seek, volume, audio, subtitles, pictureInPicture, fullscreen
    var title: String {
        switch self {
        case .seek: return "Skip backward / forward"
        case .volume: return "Volume"
        case .audio: return "Audio tracks"
        case .subtitles: return "Subtitles"
        case .pictureInPicture: return "Picture in Picture"
        case .fullscreen: return "Full screen"
        }
    }
    var symbol: String {
        switch self {
        case .seek: return "gobackward.10"
        case .volume: return "speaker.wave.2"
        case .audio: return "waveform"
        case .subtitles: return "captions.bubble"
        case .pictureInPicture: return "pip"
        case .fullscreen: return "arrow.up.left.and.arrow.down.right"
        }
    }
}

struct ControllerLayoutOptions: Codable, Equatable {
    var arrangement: ControllerArrangement = .inline
    var size: ControllerSize = .regular
    var spacing: Double = 0
    var progressHeight: Double = 8
    var timeDisplay: ControllerTimeDisplay = .duration
    var showEpisodesButton = true
    var visibleButtons: Set<ControllerButton> = Set(ControllerButton.allCases)

    init() {}

    private enum CodingKeys: String, CodingKey {
        case arrangement, size, spacing, progressHeight, timeDisplay, showEpisodesButton, visibleButtons
    }

    init(from decoder: Decoder) throws {
        let values = try decoder.container(keyedBy: CodingKeys.self)
        arrangement = try values.decodeIfPresent(ControllerArrangement.self, forKey: .arrangement) ?? .inline
        size = try values.decodeIfPresent(ControllerSize.self, forKey: .size) ?? .regular
        spacing = try values.decodeIfPresent(Double.self, forKey: .spacing) ?? 0
        progressHeight = try values.decodeIfPresent(Double.self, forKey: .progressHeight) ?? 8
        timeDisplay = try values.decodeIfPresent(ControllerTimeDisplay.self, forKey: .timeDisplay) ?? .duration
        showEpisodesButton = try values.decodeIfPresent(Bool.self, forKey: .showEpisodesButton) ?? true
        visibleButtons = try values.decodeIfPresent(Set<ControllerButton>.self, forKey: .visibleButtons) ?? Set(ControllerButton.allCases)
    }

    var tools: [ControllerButton] { ControllerButton.allCases.filter { $0 != .seek && visibleButtons.contains($0) } }
    var minimumHeight: Double { max(48, Double(size.play) + (arrangement == .timelineAbove ? 40 : 10)) }
    func normalized() -> Self {
        var copy = self
        copy.spacing = spacing.isFinite ? min(8, max(0, spacing)) : 0
        copy.progressHeight = progressHeight.isFinite ? min(16, max(2, progressHeight)) : 8
        return copy
    }
    func plan(width: CGFloat, height: Double, previousNext: Bool) -> ControllerLayoutPlan {
        let transportCount = (showEpisodesButton ? 1 : 0) + (previousNext ? 2 : 0) + (visibleButtons.contains(.seek) ? 2 : 0)
        let transportWidth = size.play + Double(transportCount) * (size.button + spacing)
        let toolsWidth = Double(tools.count) * size.button + Double(max(0, tools.count - 1)) * spacing
        let stacked = arrangement == .timelineAbove || width < transportWidth + toolsWidth + 180
        let overflow = width < transportWidth + toolsWidth + 40 && !tools.isEmpty
        return ControllerLayoutPlan(stacked: stacked, overflow: overflow,
                                    height: max(48, height, Double(size.play) + (stacked ? 40 : 10)))
    }
}

struct ControllerLayoutPlan {
    let stacked: Bool
    let overflow: Bool
    let height: Double
}

/// Shared by the functional player and Settings preview so spacing and width stay identical.
struct ControllerRail<Transport: View, Tools: View, Overflow: View, Timeline: View>: View {
    let options: ControllerLayoutOptions
    let height: Double
    let previousNext: Bool
    @ViewBuilder var transport: () -> Transport
    @ViewBuilder var tools: () -> Tools
    @ViewBuilder var overflow: () -> Overflow
    @ViewBuilder var timeline: () -> Timeline
    private let measuredWidth = State<CGFloat>(initialValue: 800)
    private var plan: ControllerLayoutPlan { options.plan(width: measuredWidth.wrappedValue, height: height, previousNext: previousNext) }

    var body: some View {
        GeometryReader { geometry in
            Group {
                if plan.stacked {
                    VStack(spacing: 0) {
                        timelineRow
                        HStack(spacing: 10) {
                            transport().fixedSize()
                            Spacer(minLength: 10)
                            utilityControls
                        }.frame(maxHeight: .infinity)
                    }.padding(.vertical, 4)
                } else {
                    HStack(spacing: 10) {
                        transport().fixedSize()
                        timelineRow
                        utilityControls
                    }
                }
            }
            .padding(.horizontal, 10).frame(width: geometry.size.width, height: plan.height)
            .onChange(of: geometry.size.width, initial: true) { _, width in measuredWidth.wrappedValue = width }
        }
        .frame(height: plan.height)
    }
    @ViewBuilder private var utilityControls: some View {
        if plan.overflow { overflow().fixedSize() } else { tools().fixedSize() }
    }
    private var timelineRow: some View {
        timeline().frame(height: 32).frame(maxWidth: .infinity)
    }
}
