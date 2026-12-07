#!/usr/bin/env python
"""Real Python 2.7/3 runtime checks against versioned Live API fixtures.

These fixtures exercise the adapter, not an installed copy of Ableton Live.
"""
from __future__ import absolute_import, division, unicode_literals
import io
import math
import os
import shutil
import struct
import sys
import tempfile
import types
import unittest
import uuid
import xml.etree.ElementTree as ET

sys.dont_write_bytecode = True
PROJECT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SCRIPT = os.path.join(PROJECT, 'Integration', 'AbletonLive', 'DCCI_Link', 'bridge.py')
if sys.version_info[0] < 3:
    import imp
    B = vars(imp.load_source(str('dcci_live_bridge'), str(SCRIPT)))
else:
    import importlib.util
    spec = importlib.util.spec_from_file_location('dcci_live_bridge', SCRIPT)
    _module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(_module)
    B = vars(_module)
Bridge, REQUEST, STATUS = B['Bridge'], B['REQUEST'], B['STATUS']
MAGIC, VERSION = B['MAGIC'], B['VERSION']


class Observable(object):
    def __init__(self):
        self.callbacks = {}

    def __getattr__(self, name):
        if name.startswith('add_') and name.endswith('_listener'):
            field = name[4:-9]
            return lambda callback: self.callbacks.setdefault(field, []).append(callback)
        if name.startswith('remove_') and name.endswith('_listener'):
            field = name[7:-9]
            return lambda callback: self.callbacks.get(field, []).remove(callback)
        raise AttributeError(name)

    def notify(self, name):
        for callback in list(self.callbacks.get(name, [])):
            callback()


class Parameter(Observable):
    def __init__(self, name='Volume', value=0.75, low=0, high=1, version=12):
        Observable.__init__(self)
        self.name, self._value, self.min, self.max = name, value, low, high
        self.writes, self.begins, self.ends = 0, 0, 0
        self.is_enabled = True
        if version >= 11:
            self.original_name, self.default_value = name, 0.85

    @property
    def value(self):
        return self._value

    @value.setter
    def value(self, value):
        if not self.min <= value <= self.max:
            raise ValueError('parameter out of range')
        self._value, self.writes = value, self.writes + 1
        self.notify('value')

    def str_for_value(self, value):
        return '-inf dB' if value <= 0 else '%.3f dB' % (-60 + 66 * value)

    def begin_gesture(self):
        self.begins += 1

    def end_gesture(self):
        self.ends += 1


class Device(Observable):
    def __init__(self, token=None, version=12, children=None):
        Observable.__init__(self)
        self.parameters = [Parameter('DCC-I Runtime ' + token, version=version)] if token else []
        self.chains = [] if children is None else [types.SimpleNamespace(devices=children)] if hasattr(types, 'SimpleNamespace') else [Chain(children)]


class Chain(Observable):
    def __init__(self, devices):
        Observable.__init__(self)
        self.devices = devices


class Mixer(object):
    def __init__(self, version):
        self.volume, self.panning = Parameter(version=version), Parameter('Pan', 0, -1, 1, version)
        if version >= 11:
            self.panning_mode = 0


class Track(Observable):
    def __init__(self, name, token=None, version=12):
        Observable.__init__(self)
        self.name, self.mixer_device = name, Mixer(version)
        self.devices = [Device(token, version)] if token else []
        self.solo, self.mute = False, False


class View(object):
    selected_track = None


class Song(Observable):
    def __init__(self, tracks, version=12):
        Observable.__init__(self)
        self.tracks, self.return_tracks = tracks, []
        self.master_track, self.view = Track('Master', version=version), View()


class LiveBridgeTests(unittest.TestCase):
    def setUp(self):
        self.root = tempfile.mkdtemp(prefix='DCCI-Live-')
        self.time, self.sequence, self.engine = 100000, 1, None
        self.token, self.identity, self.pid = uuid.uuid4().hex, 7, 12345

    def tearDown(self):
        if self.engine is not None:
            self.engine.close()
        shutil.rmtree(self.root)

    def source(self, token=None, name='Vocal', pid=None):
        token = token or self.token
        info = ET.Element('DCCI_LIVE_INSTANCE', version='1', token=token,
                          identity=str(self.identity), hostName=name, ownerPid=str(self.pid if pid is None else pid))
        with io.open(os.path.join(self.root, token + '.info'), 'wb') as output:
            output.write(ET.tostring(info, encoding='utf-8'))
        self.request(token=token)

    def request(self, mask=0, linked=0, nonce=0, position=0.5, pan=0, solo=0, mute=0, gestures=0, token=None):
        token = token or self.token
        self.sequence += 1
        data = REQUEST.pack(MAGIC, VERSION, self.sequence, self.time, self.identity, nonce,
                            mask, linked, gestures, 0, position, pan, solo, mute)
        with io.open(os.path.join(self.root, token + '.request'), 'wb') as output:
            output.write(data)
        return data

    def start(self, song):
        self.engine = Bridge(song, root=self.root, clock=lambda: self.time, pid=self.pid)
        self.engine.tick()
        return self.engine

    def tick(self, milliseconds=100):
        self.time += milliseconds
        self.engine.tick()

    def status(self, token=None):
        with io.open(os.path.join(self.root, (token or self.token) + '.status'), 'rb') as source:
            data = source.read()
        self.assertEqual(len(data), 80)
        return STATUS.unpack(data)

    def test_wire_sizes_and_localized_db_strings(self):
        self.assertEqual(REQUEST.size, 72)
        self.assertEqual(STATUS.size, 80)
        for value, expected in (('-inf dB', -100), ('-\u221e', -100), ('\u221212,3\u202fdB', -12.3), ('+6.0 dB', 6)):
            self.assertAlmostEqual(B['parse_db'](value), expected)
        for invalid in ('nan', 'inf', '99 dB', '6 dB trailing', ''):
            self.assertRaises(ValueError, B['parse_db'], invalid)

    def test_live_10_and_python3_minimum_api_contract(self):
        # Live 13 uses the same minimum Python 3 fixture contract here. This
        # exercises our adapter and is not a native Live 13 certification.
        for version in (10, 11, 12, 13):
            if self.engine is not None:
                self.engine.close()
            self.source()
            track = Track('Vocal', self.token, version)
            self.start(Song([track], version))
            status = self.status()
            self.assertEqual(status[0:2], (MAGIC, VERSION))
            self.assertEqual(status[6:8], (1, 1))
            self.assertAlmostEqual(status[8], 0.75)
            self.assertAlmostEqual(status[9], -10.5)
            self.assertEqual(track.mixer_device.volume.writes, 0)
            self.assertEqual(status[14] < 0, version == 10)

    def test_link_adopts_host_without_a_volume_or_pan_write(self):
        self.source()
        track = Track('Vocal', self.token)
        self.start(Song([track]))
        nonce = self.status()[5]
        self.request(linked=1, nonce=nonce)
        self.tick()
        self.assertEqual(track.mixer_device.volume.writes, 0)
        self.assertEqual(track.mixer_device.panning.writes, 0)

    def test_controls_use_native_ranges_and_read_back_actual_db(self):
        self.source()
        track = Track('Vocal', self.token)
        self.start(Song([track]))
        nonce = self.status()[5]
        self.request(mask=15, linked=1, nonce=nonce, position=0.6, pan=-0.4, solo=1, mute=1)
        self.tick()
        self.assertAlmostEqual(track.mixer_device.volume.value, 0.6, places=5)
        self.assertAlmostEqual(track.mixer_device.panning.value, -0.4, places=5)
        self.assertTrue(track.solo and track.mute)
        status = self.status()
        self.assertAlmostEqual(status[9], -20.4, places=3)
        self.assertEqual(status[11:13], (1, 1))
        writes = track.mixer_device.volume.writes
        self.tick()
        self.assertEqual(track.mixer_device.volume.writes, writes)

    def test_feedback_tracks_host_changes_without_writing_back(self):
        self.source()
        track = Track('Vocal', self.token)
        self.start(Song([track]))
        for i in range(10):
            track.mixer_device.volume._value = 0.2 + i * 0.03
            self.tick()
        self.assertEqual(track.mixer_device.volume.writes, 0)
        self.assertAlmostEqual(self.status()[8], 0.47, places=5)

    def test_uuid_binding_survives_duplicate_names_and_reordering(self):
        self.source(name='Duplicate')
        correct, other = Track('Duplicate', self.token), Track('Duplicate')
        song = Song([other, correct])
        self.start(song)
        nonce = self.status()[5]
        self.assertEqual(self.status()[6], 2)
        song.tracks = [correct, other]
        song.notify('tracks')
        self.tick()
        self.assertEqual(self.status()[6], 1)
        self.assertEqual(self.status()[5], nonce)
        self.request(mask=1, linked=1, nonce=nonce, position=0.35)
        self.tick()
        self.assertAlmostEqual(correct.mixer_device.volume.value, 0.35, places=5)
        self.assertEqual(other.mixer_device.volume.writes, 0)

    def test_unique_name_fallback_is_limited_to_same_live_process(self):
        self.source(name='Vocal', pid=self.pid + 1)
        track = Track('Vocal')
        self.start(Song([track]))
        self.assertFalse(os.path.exists(os.path.join(self.root, self.token + '.status')))
        self.source(name='Vocal')
        self.tick(600)
        self.assertEqual(self.status()[6], 1)

    def test_ambiguous_name_fallback_never_moves_a_track(self):
        self.source(name='Duplicate')
        tracks = [Track('Duplicate'), Track('Duplicate')]
        self.start(Song(tracks))
        self.request(mask=1, linked=1, nonce=99)
        self.tick()
        self.assertFalse(os.path.exists(os.path.join(self.root, self.token + '.status')))
        self.assertEqual(sum(t.mixer_device.volume.writes for t in tracks), 0)

    def test_rack_device_runtime_marker_maps_to_owning_track(self):
        self.source()
        track = Track('Renamed in Live')
        track.devices = [Device(children=[Device(self.token)])]
        self.start(Song([track]))
        self.assertEqual(self.status()[6], 1)

    def test_reconnect_drops_old_requests_and_uses_new_binding(self):
        self.source()
        track, song = Track('Vocal', self.token), None
        song = Song([track])
        self.start(song)
        old_nonce = self.status()[5]
        self.request(mask=1, linked=1, nonce=old_nonce, position=0.2)
        self.engine.close()
        self.start(song)
        self.assertNotEqual(self.status()[5], old_nonce)
        self.assertEqual(track.mixer_device.volume.writes, 0)
        self.request(mask=1, linked=1, nonce=old_nonce, position=0.2)
        self.tick()
        self.assertEqual(track.mixer_device.volume.writes, 0)

    def test_gestures_are_balanced_on_unlink_expired_lease_and_disconnect(self):
        self.source()
        track = Track('Vocal', self.token)
        self.start(Song([track]))
        nonce = self.status()[5]
        self.request(mask=1, linked=1, nonce=nonce, gestures=1, position=0.5)
        self.tick()
        self.assertEqual((track.mixer_device.volume.begins, track.mixer_device.volume.ends), (1, 0))
        self.request(linked=0, nonce=nonce)
        self.tick()
        self.assertEqual(track.mixer_device.volume.ends, 1)
        self.request(linked=1, nonce=nonce, gestures=1)
        self.tick()
        self.tick(2000)
        self.assertEqual(track.mixer_device.volume.begins, track.mixer_device.volume.ends)
        self.assertFalse(os.path.exists(os.path.join(self.root, self.token + '.status')))

    def test_returns_master_selection_and_disabled_pan_capabilities(self):
        self.source(name='Master')
        song = Song([Track('Audio')])
        song.master_track.devices = [Device(self.token)]
        self.start(song)
        self.assertEqual(self.status()[6], 2)
        self.assertEqual(self.status()[13], 19)
        self.request(mask=16, nonce=self.status()[5])
        self.tick()
        self.assertIs(song.view.selected_track, song.master_track)
        song.master_track.mixer_device.panning_mode = 1
        self.tick(600)
        self.assertEqual(self.status()[13], 17)

    def test_bad_records_do_not_write_and_valid_records_recover(self):
        self.source()
        track = Track('Vocal', self.token)
        self.start(Song([track]))
        for invalid in (b'bad', b'\0' * 72, self.request(position=float('nan'))):
            with io.open(os.path.join(self.root, self.token + '.request'), 'wb') as output:
                output.write(invalid)
            self.tick()
        self.assertEqual(track.mixer_device.volume.writes, 0)
        self.request()
        self.tick(600)
        self.assertEqual(self.status()[7], 1)

    def test_unicode_paths_names_and_atomic_replacements(self):
        old = self.root
        self.root = os.path.join(self.root, '\u5de5\u4f5c\u5ba4')
        os.makedirs(self.root)
        self.source(name='\u4e3b\u5531')
        self.start(Song([Track('\u4e3b\u5531', self.token)]))
        self.assertEqual(self.status()[6], 1)
        self.engine.close()
        self.engine = None
        self.root = old

    def test_close_detaches_all_callbacks_and_no_processing_copies_exist(self):
        self.source()
        track, song = Track('Vocal', self.token), None
        song = Song([track])
        self.start(song)
        self.assertTrue(self.engine.listeners)
        self.engine.close()
        self.assertFalse(self.engine.listeners)
        self.assertFalse(self.engine.bindings)
        self.assertEqual(sum(len(v) for v in song.callbacks.values()), 0)
        self.assertEqual(sum(len(v) for v in track.callbacks.values()), 0)
        self.assertEqual(track.mixer_device.volume.writes, 0)
        self.assertFalse(os.path.exists(os.path.join(self.root, self.token + '.status')))

    def test_surface_package_imports_and_disconnects_on_each_python_runtime(self):
        framework, module = types.ModuleType(str('_Framework')), types.ModuleType(str('_Framework.ControlSurface'))
        song = Song([Track('Vocal', self.token)])

        class Surface(object):
            def __init__(self, c_instance):
                self._song = c_instance
            def song(self):
                return self._song
            def log_message(self, message):
                pass
            def update_display(self):
                pass
            def disconnect(self):
                pass

        module.ControlSurface = Surface
        sys.modules['_Framework'], sys.modules['_Framework.ControlSurface'] = framework, module
        sys.path.insert(0, os.path.dirname(os.path.dirname(SCRIPT)))
        try:
            import DCCI_Link
            import DCCI_Link.surface
            DCCI_Link.surface.Bridge = lambda current, log: Bridge(current, root=self.root, clock=lambda: self.time, pid=self.pid)
            self.source()
            surface = DCCI_Link.create_instance(song)
            surface.update_display()
            surface.disconnect()
            self.assertIsNone(surface._dcci_bridge)
        finally:
            sys.path.pop(0)


if __name__ == '__main__':
    unittest.main(verbosity=2)
