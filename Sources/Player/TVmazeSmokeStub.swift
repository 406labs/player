import AppKit
import PlayerCore
import PlayerPresentation

/// Canned TVmaze answers so UI tests can render cards with series data offline.
enum TVmazeSmokeStub {
    private static func png(_ size: NSSize, _ draw: @escaping (NSRect) -> Void) -> Data {
        let image = NSImage(size: size, flipped: false) { bounds in draw(bounds); return true }
        guard let tiff = image.tiffRepresentation, let rep = NSBitmapImageRep(data: tiff) else { return Data() }
        return rep.representation(using: .png, properties: [:]) ?? Data()
    }

    private static let poster = png(NSSize(width: 420, height: 590)) { bounds in
        NSGradient(colors: [NSColor(srgbRed: 0.05, green: 0.2, blue: 0.35, alpha: 1), NSColor(srgbRed: 0.1, green: 0.6, blue: 0.5, alpha: 1)])?
            .draw(in: bounds, angle: -70)
        let text = NSAttributedString(string: "NORTHERN\nLIGHTS", attributes: [
            .font: NSFont.systemFont(ofSize: 54, weight: .heavy), .foregroundColor: NSColor.white])
        text.draw(at: NSPoint(x: 40, y: 250))
    }
    private static let face = png(NSSize(width: 200, height: 300)) { bounds in
        NSColor(srgbRed: 0.8, green: 0.55, blue: 0.4, alpha: 1).setFill(); bounds.fill()
    }

    private static let show = #"""
    {"id":77,"name":"Northern Lights","url":"https://www.tvmaze.com/shows/77","genres":["Drama","Mystery"],"status":"Running",
     "premiered":"2018-09-02","network":{"name":"Aurora TV"},"rating":{"average":8.4},"externals":{"imdb":"tt0000077"},
     "image":{"medium":"https://static.tvmaze.com/poster.png","original":"https://static.tvmaze.com/poster.png"},
     "summary":"<p>A small town under the aurora hides a secret that only the night shift seems to notice.</p>"}
    """#

    private static var episodes: String {
        let names = ["Cold Open", "The Long Dark", "Signal Fade", "Midnight Sun", "Whiteout", "The Watchers", "Thaw", "Aurora"]
        let rows = names.enumerated().map { index, name in
            #"{"id":\#(100 + index),"name":"\#(name)","season":2,"number":\#(index + 1),"type":"regular","airdate":"2020-0\#(index + 1)-01","summary":"<p>The town faces a long night as an old rivalry resurfaces and the sheriff must decide whom to trust before the lights fade for good.</p>","image":{"medium":"https://static.tvmaze.com/poster.png"}}"#
        }
        return "[" + rows.joined(separator: ",") + "]"
    }

    private static let cast = (1...6).map { index in
        #"{"person":{"id":\#(index),"name":"Actor Number\#(index)","url":"https://www.tvmaze.com/people/\#(index)","image":{"medium":"https://static.tvmaze.com/face.png"}},"character":{"name":"Character \#(index)"}}"#
    }.joined(separator: ",")

    static func install() {
        let http = TVmazeHTTP(directory: nil) { request in
            let url = request.url!
            let body: Data
            switch (url.host, url.path) {
            case ("static.tvmaze.com", "/poster.png"): body = poster
            case ("static.tvmaze.com", _): body = face
            case (_, "/search/shows"): body = Data("[{\"score\":1,\"show\":\(show)}]".utf8)
            case (_, "/shows/77"): body = Data(show.utf8)
            case (_, "/shows/77/episodes"): body = Data(episodes.utf8)
            case (_, "/shows/77/cast"): body = Data("[\(cast)]".utf8)
            default: body = Data("[]".utf8)
            }
            return (body, HTTPURLResponse(url: url, statusCode: 200, httpVersion: nil, headerFields: nil)!)
        }
        TVmazeService.shared = TVmazeService(http: http, matchFile: nil)
    }
}
