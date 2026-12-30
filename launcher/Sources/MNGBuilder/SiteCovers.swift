import Combine
import CoreGraphics
import Foundation
import ImageIO

/// The cases' pictures from mac-native-games.com, the same set the website's Cover Flow cuts (user 2026-12-30).
/// The site keeps every game's key art side by side in `/covers/cases.jpg`, in its SPRITES order (GameCatalog.all),
/// and prints a logo on four Zelda cases from `/covers/logos/<game>.webp`. Each launch reads the home page for
/// SPRITES, COVERS_V.cases and the logo hashes: a new picture, a new game or a new logo recuts the tiles; the same
/// stamp leaves the cache as it is. A case shows its tile once it is there, else its GameTDB cover, else its built
/// app's icon.
@MainActor
final class SiteCovers: ObservableObject {
    static let shared = SiteCovers(cache: SiteCoverCache(folder: folder))

    /// Counts the tiles written this session: the cases observing it draw again.
    @Published private(set) var arrived = 0

    private let cache: SiteCoverCache
    private var known: [String: String?] = [:]
    private var asked = false
    private var running = false

    init(cache: SiteCoverCache) { self.cache = cache }

    /// ~/Library/Caches/<the Launcher's bundle id>/site-covers (MNG_HOME: the tests).
    nonisolated static var folder: URL {
        GameCovers.folder.deletingLastPathComponent().appendingPathComponent("site-covers")
    }

    /// The cut tile of `game`, if this Mac already has one.
    func path(_ game: String) -> String? {
        if let seen = known[game] { return seen }
        let found = cache.tile(game)?.path
        known[game] = found
        return found
    }

    /// Each launch asks the home page whether the pictures, the games or the logos changed (user 2026-12-30).
    func fetch() {
        guard !asked else { return }
        asked = true
        guard !running else { return }
        running = true
        Task { await download() }
    }

    private func download() async {
        let version = Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String ?? "dev"
        defer { running = false }
        // the home page names SPRITES, the sprite's hash and each logo's place; the catalog's order is the fallback
        let html = await SiteCoverDownload.fetch(SiteCoverDownload.homeURL, version: version, limit: SiteCoverDownload.pageLimit)
            .flatMap { String(data: $0, encoding: .utf8) }
        // the home page unread: keep the tiles already cut; a first launch still tries the sprite
        if html.flatMap(SiteCoverSheet.parse) == nil, cache.stamp() != nil, !cache.needsTiles(GameCatalog.all) {
            CoverFlowTrace.note("site covers: home page unread, tiles kept")
            return
        }
        let sheet = html.flatMap(SiteCoverSheet.parse) ?? SiteCoverSheet.fallback
        let stamp = SiteCoverStamp(sheet: sheet, catalog: GameCatalog.all)
        // the same pictures, the same games, every tile already cut: keep the cache
        if cache.stamp() == stamp, !cache.needsTiles(sheet.sprites) {
            CoverFlowTrace.note("site covers: stamp \(stamp.cases) unchanged")
            return
        }
        // the sprite itself is fetched again only when its hash changed or the file is gone; a new logo or a new
        // catalog game recuts from the cases.jpg already kept
        let sprite: Data
        if cache.stamp()?.cases == stamp.cases, let kept = cache.spriteData(), SiteCoverCut.image(kept) != nil {
            sprite = kept
        } else if let fresh = await SiteCoverDownload.fetch(sheet.spriteURL, version: version, limit: SiteCoverDownload.spriteLimit) {
            sprite = fresh
        } else {
            CoverFlowTrace.note("site covers: download failed, tried again next launch")
            return
        }
        guard let image = SiteCoverCut.image(sprite) else {
            CoverFlowTrace.note("site covers: download failed, tried again next launch")
            return
        }
        var logos: [String: CGImage] = [:]
        for (game, logo) in sheet.logos {
            if let data = await SiteCoverDownload.fetch(logo.url, version: version, limit: SiteCoverDownload.logoLimit),
               let picture = SiteCoverCut.image(data) {
                logos[game] = picture
            }
        }
        do {
            try cache.saveSprite(sprite)
            try cache.saveSprites(sheet.sprites)
            for game in GameCatalog.all {
                guard let slot = sheet.sprites.firstIndex(of: game),
                      let tile = SiteCoverCut.tile(image, slot: slot, count: sheet.sprites.count) else { continue }
                let drawn = SiteCoverCut.stamp(tile, logo: logos[game], place: sheet.logos[game]?.place)
                try cache.saveTile(drawn, game: game)
                known[game] = cache.tile(game)?.path
            }
            try cache.saveStamp(stamp)
            arrived += 1
            CoverFlowTrace.note("site covers: \(sheet.sprites.count) tiles cut from cases.jpg \(stamp.cases)")
        } catch {
            CoverFlowTrace.note("site covers: could not write the tiles")
        }
    }
}

/// Where the website prints a logo on a case: middle at (x, y) of the tile, `width` of the tile's width.
struct SiteCoverLogo {
    let x: CGFloat
    let y: CGFloat
    let width: CGFloat
    let hash: String
    let url: URL
    var place: SiteCoverLogoPlace { SiteCoverLogoPlace(x: x, y: y, width: width) }
}

struct SiteCoverLogoPlace {
    let x: CGFloat
    let y: CGFloat
    let width: CGFloat
}

/// The sprite's order, its address and the logos, as the website's home page writes them.
struct SiteCoverSheet {
    let sprites: [String]
    let casesHash: String
    let spriteURL: URL
    let logos: [String: SiteCoverLogo]

    static let fallback = SiteCoverSheet(
        sprites: GameCatalog.all,
        casesHash: "",
        spriteURL: SiteCoverDownload.spriteURL(hash: nil),
        logos: [
            "tk2": SiteCoverLogo(x: 0.5, y: 0.7774, width: 0.835, hash: "31d0cd6a6595",
                                 url: SiteCoverDownload.logoURL("tk2", hash: "31d0cd6a6595")),
            "totk": SiteCoverLogo(x: 0.5, y: 0.7534, width: 0.71, hash: "3509644129e0",
                                  url: SiteCoverDownload.logoURL("totk", hash: "3509644129e0")),
            "bw2": SiteCoverLogo(x: 0.5, y: 0.7901, width: 0.86, hash: "878bd108515a",
                                 url: SiteCoverDownload.logoURL("bw2", hash: "878bd108515a")),
            "botw": SiteCoverLogo(x: 0.5, y: 0.7508, width: 0.79, hash: "7487a8780177",
                                  url: SiteCoverDownload.logoURL("botw", hash: "7487a8780177")),
        ])

    /// Reads SPRITES, COVERS_V.cases and COVER_LOGOS from the home page. A page that names none of them is ignored.
    static func parse(_ html: String) -> SiteCoverSheet? {
        guard let sprites = list(html, named: "SPRITES"), !sprites.isEmpty else { return nil }
        let hash = first(html, pattern: #"COVERS_V\s*=\s*\{[^}]*"cases":\s*"([0-9a-f]+)""#) ?? ""
        var logos: [String: SiteCoverLogo] = [:]
        if let body = first(html, pattern: #"COVER_LOGOS\s*=\s*(\{.*\})"#) {
            let entry = try? NSRegularExpression(pattern: #""(\w+)":\s*\{\s*"x":\s*([0-9.]+),\s*"y":\s*([0-9.]+),\s*"width":\s*([0-9.]+),\s*"v":\s*"([0-9a-f]+)""#)
            let ns = body as NSString
            entry?.enumerateMatches(in: body, range: NSRange(location: 0, length: ns.length)) { match, _, _ in
                guard let match, match.numberOfRanges == 6,
                      let x = Double(ns.substring(with: match.range(at: 2))),
                      let y = Double(ns.substring(with: match.range(at: 3))),
                      let width = Double(ns.substring(with: match.range(at: 4))) else { return }
                let game = ns.substring(with: match.range(at: 1))
                let version = ns.substring(with: match.range(at: 5))
                logos[game] = SiteCoverLogo(x: x, y: y, width: width, hash: version,
                                            url: SiteCoverDownload.logoURL(game, hash: version))
            }
        }
        return SiteCoverSheet(sprites: sprites, casesHash: hash, spriteURL: SiteCoverDownload.spriteURL(hash: hash.isEmpty ? nil : hash),
                              logos: logos.isEmpty ? fallback.logos : logos)
    }

    private static func list(_ html: String, named: String) -> [String]? {
        guard let body = first(html, pattern: #"const \#(named)\s*=\s*\[(.*?)\]"#, lines: true) else { return nil }
        // 'oot', 'dkb', ... : the quoted keys, in order (split on the quotes would keep the commas: split drops the
        // empty piece before the first quote)
        guard let regex = try? NSRegularExpression(pattern: #"'(\w+)'"#) else { return nil }
        let ns = body as NSString
        let names = regex.matches(in: body, range: NSRange(location: 0, length: ns.length)).map {
            ns.substring(with: $0.range(at: 1))
        }
        return names.isEmpty ? nil : names
    }

    private static func first(_ html: String, pattern: String, lines: Bool = false) -> String? {
        let options: NSRegularExpression.Options = lines ? [.dotMatchesLineSeparators] : []
        guard let regex = try? NSRegularExpression(pattern: pattern, options: options),
              let match = regex.firstMatch(in: html, range: NSRange(html.startIndex..., in: html)),
              match.numberOfRanges >= 2, let range = Range(match.range(at: 1), in: html) else { return nil }
        return String(html[range])
    }
}

/// What was cut last time: the sprite's hash, the SPRITES list, each logo's hash, and the catalog the tiles were cut for.
struct SiteCoverStamp: Codable, Equatable {
    var cases: String
    var sprites: [String]
    var logos: [String: String]
    var catalog: [String]

    init(cases: String, sprites: [String], logos: [String: String], catalog: [String]) {
        self.cases = cases
        self.sprites = sprites
        self.logos = logos
        self.catalog = catalog
    }

    init(sheet: SiteCoverSheet, catalog: [String]) {
        self.init(cases: sheet.casesHash, sprites: sheet.sprites,
                  logos: sheet.logos.mapValues(\.hash), catalog: catalog)
    }
}

enum SiteCoverDownload {
    static let homeURL = URL(string: "https://mac-native-games.com/")!
    static func spriteURL(hash: String?) -> URL {
        let query = hash.map { "?v=\($0)" } ?? ""
        return URL(string: "https://mac-native-games.com/covers/cases.jpg\(query)")!
    }
    static func logoURL(_ game: String, hash: String?) -> URL {
        let query = hash.map { "?v=\($0)" } ?? ""
        return URL(string: "https://mac-native-games.com/covers/logos/\(game).webp\(query)")!
    }
    /// The home page is a few hundred KB; cases.jpg is about 4.8 MB; a logo is a few tens of KB.
    static let pageLimit = 2 << 20
    static let spriteLimit = 8 << 20
    static let logoLimit = 1 << 20
    static let timeout: TimeInterval = 20

    static func fetch(_ url: URL, version: String, limit: Int) async -> Data? {
        var request = URLRequest(url: url, cachePolicy: .reloadIgnoringLocalCacheData, timeoutInterval: timeout)
        request.setValue("MNG-Launcher/\(version)", forHTTPHeaderField: "User-Agent")
        do {
            let (body, response) = try await session.data(for: request)
            guard let http = response as? HTTPURLResponse, http.statusCode == 200 else { return nil }
            guard body.count <= limit, !body.isEmpty else { return nil }
            return body
        } catch {
            return nil
        }
    }

    private static let session: URLSession = {
        let config = URLSessionConfiguration.ephemeral
        config.urlCache = nil
        config.httpMaximumConnectionsPerHost = 1
        config.timeoutIntervalForRequest = timeout
        config.timeoutIntervalForResource = timeout * 2
        return URLSession(configuration: config)
    }()
}

enum SiteCoverCut {
    /// Decode a JPEG or WebP the site sent.
    static func image(_ data: Data) -> CGImage? {
        guard let source = CGImageSourceCreateWithData(data as CFData, nil) else { return nil }
        return CGImageSourceCreateImageAtIndex(source, 0, nil)
    }

    /// One game's tile: the sprite is `count` equal columns, SPRITES order, as the website's Cover Flow.
    static func tile(_ sprite: CGImage, slot: Int, count: Int) -> CGImage? {
        guard count > 0, slot >= 0, slot < count, sprite.width >= count, sprite.height > 0 else { return nil }
        let width = sprite.width / count
        let x = slot * width
        guard width > 0, x + width <= sprite.width else { return nil }
        return sprite.cropping(to: CGRect(x: x, y: 0, width: width, height: sprite.height))
    }

    /// Draw the site's logo on the tile, middle at (x, y), width as a share of the tile. No logo: the tile as cut.
    static func stamp(_ tile: CGImage, logo: CGImage?, place: SiteCoverLogoPlace?) -> CGImage {
        guard let logo, let place else { return tile }
        let w = tile.width, h = tile.height
        guard w > 0, h > 0, let ctx = CGContext(data: nil, width: w, height: h, bitsPerComponent: 8, bytesPerRow: 0,
                                                space: CGColorSpaceCreateDeviceRGB(),
                                                bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue) else { return tile }
        ctx.draw(tile, in: CGRect(x: 0, y: 0, width: w, height: h))
        let logoW = CGFloat(w) * place.width
        let logoH = logoW * CGFloat(logo.height) / CGFloat(max(logo.width, 1))
        // CGContext origin is bottom left; the site's y is from the top, and the logo is centred on that point.
        let cx = CGFloat(w) * place.x
        let cy = CGFloat(h) * (1 - place.y)
        ctx.draw(logo, in: CGRect(x: cx - logoW / 2, y: cy - logoH / 2, width: logoW, height: logoH))
        return ctx.makeImage() ?? tile
    }
}

/// The downloaded sprite, the stamp it was cut with, and the cut tiles.
struct SiteCoverCache {
    let folder: URL

    func sprite() -> URL { folder.appendingPathComponent("cases.jpg") }
    func spritesFile() -> URL { folder.appendingPathComponent("sprites.json") }
    func stampFile() -> URL { folder.appendingPathComponent("stamp.json") }
    func tile(_ game: String) -> URL? {
        let file = folder.appendingPathComponent(game + ".jpg")
        return GameCatalog.all.contains(game) && FileManager.default.fileExists(atPath: file.path) ? file : nil
    }

    /// A catalog game the sprite names still has no tile: cut again.
    func needsTiles(_ sprites: [String]) -> Bool {
        let wanted = GameCatalog.all.filter { sprites.contains($0) }
        return wanted.isEmpty || wanted.contains { tile($0) == nil }
    }

    func spriteData() -> Data? { try? Data(contentsOf: sprite()) }

    func stamp() -> SiteCoverStamp? {
        guard let data = try? Data(contentsOf: stampFile()) else { return nil }
        return try? JSONDecoder().decode(SiteCoverStamp.self, from: data)
    }

    func saveSprite(_ data: Data) throws {
        try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        try data.write(to: sprite(), options: .atomic)
    }

    func saveSprites(_ names: [String]) throws {
        try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        try JSONEncoder().encode(names).write(to: spritesFile(), options: .atomic)
    }

    func saveStamp(_ stamp: SiteCoverStamp) throws {
        try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        try JSONEncoder().encode(stamp).write(to: stampFile(), options: .atomic)
    }

    func saveTile(_ image: CGImage, game: String) throws {
        try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        let file = folder.appendingPathComponent(game + ".jpg")
        guard let dest = CGImageDestinationCreateWithURL(file as CFURL, "public.jpeg" as CFString, 1, nil) else {
            throw CocoaError(.fileWriteUnknown)
        }
        CGImageDestinationAddImage(dest, image, [kCGImageDestinationLossyCompressionQuality: 0.9] as CFDictionary)
        guard CGImageDestinationFinalize(dest) else { throw CocoaError(.fileWriteUnknown) }
    }
}
