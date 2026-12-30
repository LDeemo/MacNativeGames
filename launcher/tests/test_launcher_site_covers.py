"""MNG Launcher: a case's picture is cut from mac-native-games.com's cases.jpg, the same sprite the website's Cover
Flow uses (user 2026-12-30). The source holds the download and the cut, never a picture; the tiles stay in the
player's cache. A Switch 2 game GameTDB has no cover for (oot, tk2, ...) still gets its tile."""
from pathlib import Path
import re
import unittest

from _repos import MAC  # noqa: E402  (MacNativeGames/launcher)

SOURCES = MAC / 'Sources/MNGBuilder'
SITE = SOURCES / 'SiteCovers.swift'


def catalog():
    text = (SOURCES / 'GameStrings.swift').read_text()
    body = text.split('static let all = [', 1)[1].split('\n    /// ', 1)[0]
    return re.findall(r'"(\w+)"', body)


class SiteCovers(unittest.TestCase):
    def setUp(self):
        self.site = SITE.read_text()
        self.home = (SOURCES / 'HomePage.swift').read_text()

    def test_the_sprite_is_the_website_s_cases_jpg(self):
        self.assertIn('https://mac-native-games.com/covers/cases.jpg', self.site)
        self.assertIn('https://mac-native-games.com/', self.site)
        self.assertIn('covers/logos/', self.site)
        # one file names the picture addresses
        hits = sorted(str(p.relative_to(MAC)) for p in MAC.rglob('*')
                      if p.is_file() and '.build' not in p.parts and '__pycache__' not in p.parts
                      and 'covers/cases.jpg' in p.read_bytes().decode('utf-8', 'ignore'))
        self.assertEqual(hits, ['Sources/MNGBuilder/SiteCovers.swift', 'tests/test_launcher_site_covers.py'])

    def test_a_tile_is_one_column_of_the_sprite_in_sprites_order(self):
        self.assertIn('sprite.width / count', self.site)
        self.assertIn('sheet.sprites.firstIndex(of: game)', self.site)
        self.assertIn('named: "SPRITES"', self.site)
        self.assertIn("pattern: #\"'(\\w+)'\"#", self.site)
        # the catalog and the website's SPRITES are the same list, so a fallback cut still lands on the right game
        self.assertEqual(catalog()[0], 'oot')
        self.assertEqual(len(catalog()), 31)

    def test_the_four_zelda_logos_are_drawn_where_the_site_puts_them(self):
        for game, y, width in (('tk2', '0.7774', '0.835'), ('totk', '0.7534', '0.71'),
                               ('bw2', '0.7901', '0.86'), ('botw', '0.7508', '0.79')):
            self.assertIn(f'"{game}": SiteCoverLogo(x: 0.5, y: {y}, width: {width}', self.site)

    def test_the_cases_ask_the_site_first_then_gametdb_then_the_icon(self):
        self.assertIn('coverAddOn?.picturePath(game: game) ?? SiteCovers.shared.path(game) ?? GameCovers.shared.path(game) ?? picturePath(of: app)',
                      self.home)
        self.assertIn('siteCovers.fetch()', self.home)
        self.assertIn('@Published private(set) var arrived', self.site)

    def test_each_launch_recuts_when_the_pictures_or_the_games_change(self):
        # the home page's COVERS_V.cases, SPRITES, logo hashes and this Launcher's catalog are the stamp; a change
        # recuts, the same stamp leaves the cache (user 2026-12-30)
        self.assertIn('stamp.json', self.site)
        self.assertIn('COVERS_V', self.site)
        self.assertIn('if cache.stamp() == stamp, !cache.needsTiles(sheet.sprites)', self.site)
        self.assertIn('SiteCoverStamp(sheet: sheet, catalog: GameCatalog.all)', self.site)
        self.assertIn('catalog: GameCatalog.all', self.site)
        self.assertNotIn('7 * 24 * 3600', self.site)

    def test_the_user_agent_names_only_the_launcher(self):
        self.assertIn('request.setValue("MNG-Launcher/\\(version)", forHTTPHeaderField: "User-Agent")', self.site)
        self.assertIn('URLSessionConfiguration.ephemeral', self.site)

    def test_the_app_carries_no_cover_picture(self):
        make = (MAC / 'make_app.py').read_text()
        self.assertNotIn('cases.jpg', make)
        self.assertFalse(any(SOURCES.glob('*.jpg')))
        self.assertFalse((MAC / 'Resources/cases.jpg').exists())


if __name__ == '__main__':
    unittest.main()
