public enum VideoRenderingQuality: String, CaseIterable {
    case efficient, highQuality, automatic

    public var title: String {
        switch self {
        case .efficient: return "Efficient"
        case .highQuality: return "High Quality"
        case .automatic: return "Automatic"
        }
    }

    public var detail: String {
        switch self {
        case .efficient:
            return "Uses less processing power. Enlarged video may look slightly softer."
        case .highQuality:
            return "Keeps more detail when resizing video, with higher CPU and GPU usage."
        case .automatic:
            return "Uses High Quality when plugged in and Efficient on battery. Switches automatically when the power source changes."
        }
    }

    public func resolved(isOnACPower: Bool) -> VideoRenderingProfile {
        switch self {
        case .efficient: return .efficient
        case .highQuality: return .highQuality
        case .automatic: return isOnACPower ? .highQuality : .efficient
        }
    }
}

public enum VideoRenderingProfile: Equatable {
    case efficient, highQuality

    // Specify both profiles completely so switching restores every option,
    // including mpv's inherited chroma filter in the original quality profile.
    public var mpvOptions: [String: String] {
        switch self {
        case .efficient:
            return ["scale": "bilinear", "cscale": "bilinear", "dscale": "bilinear",
                    "sigmoid-upscaling": "no", "correct-downscaling": "no", "linear-downscaling": "no"]
        case .highQuality:
            return ["scale": "lanczos", "cscale": "", "dscale": "hermite",
                    "sigmoid-upscaling": "yes", "correct-downscaling": "yes", "linear-downscaling": "yes"]
        }
    }
}
