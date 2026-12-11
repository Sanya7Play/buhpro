import importlib.util
import json
from pathlib import Path
import tempfile
import unittest

spec = importlib.util.spec_from_file_location('publisher', Path(__file__).resolve().parents[1] / 'tools/publish_update.py')
publisher = importlib.util.module_from_spec(spec)
spec.loader.exec_module(publisher)


class PublicationTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.updates = self.root / 'updates'
        self.source = self.root / 'app.zip'
        self.source.write_bytes(b'ZIP fixture bytes')

    def publish(self, version='1.9.0', platform='linux-x64'):
        return publisher.publish(self.updates, self.source, version, platform, 'Test release')

    def test_publish_and_repeat(self):
        release = self.publish()
        self.assertEqual(self.publish()['sha256'], release['sha256'])
        package = self.updates / 'packages' / release['sha256'] / release['fileName']
        self.assertEqual(package.read_bytes(), self.source.read_bytes())
        self.assertFalse((self.updates / 'publish.lock').exists())

    def test_numeric_versions_and_downgrade(self):
        self.publish(); self.publish('1.10.0')
        with self.assertRaises(ValueError): self.publish('1.9.0')
        self.assertEqual(json.loads((self.updates / 'releases.json').read_text())['releases']['linux-x64']['version'], '1.10.0')

    def test_same_version_cannot_change_bytes(self):
        self.publish(); self.source.write_bytes(b'different bytes')
        with self.assertRaises(ValueError): self.publish()

    def test_preserve_other_platform(self):
        self.publish(platform='windows-x64'); self.publish()
        self.assertEqual(len(json.loads((self.updates / 'releases.json').read_text())['releases']), 2)

    def test_invalid_inputs(self):
        for version in ['1.2', '01.2.3', '1.2.3-beta', '65536.0.0', '../1.2.3']:
            with self.assertRaises(ValueError): self.publish(version)
        with self.assertRaises(ValueError): publisher.publish(Path('relative'), self.source, '1.2.3', 'linux-x64')
        self.source = self.root / 'setup.exe'; self.source.write_bytes(b'not a PE')
        with self.assertRaises(ValueError): self.publish(platform='windows-x64')
        with self.assertRaises(ValueError): self.publish()

    def test_invalid_catalog_preserved(self):
        self.updates.mkdir(); catalog = self.updates / 'releases.json'; catalog.write_bytes(b'{bad')
        with self.assertRaises(ValueError): self.publish()
        self.assertEqual(catalog.read_bytes(), b'{bad')

    def test_lock(self):
        self.updates.mkdir(); (self.updates / 'publish.lock').write_text('busy')
        with self.assertRaises(FileExistsError): self.publish()
        self.assertEqual((self.updates / 'publish.lock').read_text(), 'busy')

    def test_corrupt_immutable_package(self):
        release = self.publish()
        package = self.updates / 'packages' / release['sha256'] / release['fileName']
        package.write_bytes(b'changed')
        with self.assertRaises(ValueError): self.publish()


if __name__ == '__main__':
    unittest.main()
