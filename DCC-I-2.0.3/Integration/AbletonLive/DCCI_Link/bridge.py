# Copyright (c) 2026 Poise Audio.
# Live 10 / Python 2.7 and Live 11-12 / Python 3 compatible.
from __future__ import absolute_import, division, unicode_literals

import io
import math
import os
import re
import struct
import sys
import time
import xml.etree.ElementTree as ET

try:
    text_type = unicode
except NameError:
    text_type = str

MAGIC, VERSION = 0x44434C47, 1
REQUEST = struct.Struct('<IIQQQQIIIIffII')       # 72 bytes, shared with C++
STATUS = struct.Struct('<IIQQQQiIfffIIIfI')       # 80 bytes, shared with C++
TOKEN = re.compile(r'^[0-9a-fA-F-]{32}(?:[0-9a-fA-F-]{4})?$')
RUNTIME_PREFIX = 'DCC-I Runtime '
_owners = {}


def _unicode_path(value):
    return value if isinstance(value, text_type) else value.decode(sys.getfilesystemencoding() or 'utf-8')


def default_root():
    if sys.platform == 'win32':
        import ctypes
        # Python 2 os.environ can lose non-ASCII Windows account names.
        buffer = ctypes.create_unicode_buffer(32768)
        if not ctypes.windll.kernel32.GetEnvironmentVariableW('APPDATA', buffer, len(buffer)):
            raise IOError('APPDATA is unavailable')
        parent = buffer.value
    elif sys.platform == 'darwin':
        parent = os.path.join(_unicode_path(os.path.expanduser('~')), 'Library', 'Application Support')
    else:
        parent = _unicode_path(os.environ.get('XDG_CONFIG_HOME', os.path.expanduser('~/.config')))
    return os.path.join(parent, 'Poise Audio', 'DCC-I', 'LiveBridge')


def now_ms():
    return int(time.time() * 1000)


def live(timestamp, now):
    return timestamp > 0 and timestamp <= now + 1000 and timestamp > now - 1800


def finite(value):
    return not math.isnan(value) and not math.isinf(value)


def parse_db(value):
    value = text_type(value).strip().lower().replace('\u2212', '-').replace(',', '.')
    value = value.replace('\u00a0', '').replace('\u202f', '').replace(' ', '')
    if value.endswith('db'):
        value = value[:-2]
    if value in ('-inf', '-infinity', '-\u221e'):
        return -100.0
    if not re.match(r'^[+-]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)$', value):
        raise ValueError('Unrecognized Live volume display')
    result = float(value)
    if not finite(result) or not -100 <= result <= 12:
        raise ValueError('Live volume is outside the bridge range')
    return result


def read_request(path, now):
    try:
        with io.open(path, 'rb') as source:
            data = source.read(REQUEST.size + 1)
        if len(data) != REQUEST.size:
            return None
        r = REQUEST.unpack(data)
        if r[0:2] != (MAGIC, VERSION) or not live(r[3], now):
            return None
        if r[6] > 31 or r[7] > 1 or r[8] > 3 or r[12] > 1 or r[13] > 1:
            return None
        if not finite(r[10]) or not 0 <= r[10] <= 1 or not finite(r[11]) or not -1 <= r[11] <= 1:
            return None
        return r
    except (IOError, OSError, ValueError, struct.error):
        return None


def write_atomic(path, data, suffix):
    temporary = path + '.tmp-' + suffix
    try:
        with io.open(temporary, 'wb') as target:
            target.write(data)
        if sys.platform == 'win32':
            if hasattr(os, 'replace'):
                os.replace(temporary, path)
            else:
                import ctypes
                if not ctypes.windll.kernel32.MoveFileExW(temporary, path, 1):
                    raise IOError('Cannot replace DCC-I bridge record')
        else:
            os.rename(temporary, path)
    finally:
        try:
            if os.path.exists(temporary):
                os.unlink(temporary)
        except OSError:
            pass


class Binding(object):
    def __init__(self, track, device, identity, nonce, index, is_master=False):
        self.track, self.device = track, device
        self.identity, self.nonce, self.index = identity, nonce, index
        self.is_master = is_master
        self.acknowledged, self.gestures = 0, 0
        self.last_data, self.last_write = None, 0
        self.feedback, self.last_feedback, self.dirty = None, 0, True

    def end_gestures(self):
        for bit, name in ((1, 'volume'), (2, 'panning')):
            if self.gestures & bit:
                try:
                    parameter = getattr(self.track.mixer_device, name)
                    if hasattr(parameter, 'end_gesture'):
                        parameter.end_gesture()
                except (RuntimeError, AttributeError):
                    pass
        self.gestures = 0


class Bridge(object):
    """All Live API work stays on Live's control-surface/UI dispatch thread."""
    def __init__(self, song, root=None, clock=None, log=None, pid=None):
        self.song, self.root = song, root or default_root()
        self.clock, self.log = clock or now_ms, log or (lambda message: None)
        self.pid = int(os.getpid() if pid is None else pid)
        self.nonce = struct.unpack('<Q', os.urandom(8))[0] & 0x3FFFFFFFFFFFFFFF
        self.suffix = '%016x' % self.nonce
        self.sources, self.bindings, self.listeners = {}, {}, []
        self.request_cache, self.info_cache = {}, {}
        # Legacy Windows stat results can have coarse timestamps and no file
        # identity. Read those tiny records directly rather than miss a drag
        # or a same-length track rename within the same timestamp interval.
        self.cache_metadata = not (sys.platform == 'win32' and sys.version_info[0] < 3)
        self.structure_dirty = True
        self.closed, self.last_scan, self.last_tick = False, -1000, -1000
        self.last_warning = -10000
        if not os.path.isdir(self.root):
            try:
                os.makedirs(self.root)
            except OSError:
                if not os.path.isdir(self.root):
                    raise
        previous = _owners.get((self.root, self.pid))
        if previous is not None:
            previous.close()
        _owners[(self.root, self.pid)] = self
        self._watch(self.song, 'tracks', self._changed)
        self._watch(self.song, 'return_tracks', self._changed)

    def _changed(self):
        self.structure_dirty = True

    def _watch(self, target, property_name, callback):
        add = getattr(target, 'add_' + property_name + '_listener', None)
        remove = getattr(target, 'remove_' + property_name + '_listener', None)
        if add is not None and remove is not None:
            try:
                add(callback)
                self.listeners.append((remove, callback))
            except (RuntimeError, AttributeError):
                pass

    def _clear_listeners(self):
        for remove, callback in self.listeners:
            try:
                remove(callback)
            except (RuntimeError, AttributeError):
                pass
        self.listeners = []

    @staticmethod
    def _stamp(path):
        stat = os.stat(path)
        return stat.st_mtime, stat.st_size, stat.st_ino

    def _request(self, token, now):
        path = os.path.join(self.root, token + '.request')
        try:
            stamp = self._stamp(path)
            cached = self.request_cache.get(token)
            if not self.cache_metadata or cached is None or cached[0] != stamp:
                cached = stamp, read_request(path, now)
                self.request_cache[token] = cached
            request = cached[1]
            return request if request is not None and live(request[3], now) else None
        except OSError:
            self.request_cache.pop(token, None)
            return None

    def _scan_sources(self, now):
        sources = {}
        try:
            names = os.listdir(self.root)
        except OSError:
            names = []
        for filename in names[:4096]:
            if not filename.endswith('.info'):
                continue
            token = filename[:-5]
            if not TOKEN.match(token):
                continue
            r = self._request(token, now)
            if r is None:
                continue
            try:
                path = os.path.join(self.root, filename)
                stamp = self._stamp(path)
                if stamp[1] > 8192:
                    continue
                cached = self.info_cache.get(token)
                if not self.cache_metadata or cached is None or cached[0] != stamp:
                    info = ET.parse(path).getroot()
                    if info.tag != 'DCCI_LIVE_INSTANCE' or info.get('version') != '1' or info.get('token') != token:
                        continue
                    cached = stamp, (int(info.get('identity', '0')), info.get('hostName', ''), int(info.get('ownerPid', '0')))
                    self.info_cache[token] = cached
                identity, name, pid = cached[1]
                if identity <= 0 or identity != r[4]:
                    continue
                sources[token] = identity, name, pid
            except (IOError, OSError, ValueError, ET.ParseError):
                continue
        if sources != self.sources:
            self.sources, self.structure_dirty = sources, True
        for cache in (self.info_cache, self.request_cache):
            for token in list(cache):
                if token not in sources:
                    del cache[token]
        self.last_scan = now

    def _tracks(self):
        return list(self.song.tracks) + list(self.song.return_tracks) + [self.song.master_track]

    def _walk_devices(self, devices, depth=0, budget=None):
        if depth > 8:
            return
        budget = [4096] if budget is None else budget
        for device in devices:
            if budget[0] <= 0:
                return
            budget[0] -= 1
            yield device
            self._watch(device, 'parameters', self._changed)
            self._watch(device, 'chains', self._changed)
            for chain in list(getattr(device, 'chains', ())):
                self._watch(chain, 'devices', self._changed)
                for child in self._walk_devices(chain.devices, depth + 1, budget):
                    yield child

    def _rebuild(self):
        self._clear_listeners()
        self._watch(self.song, 'tracks', self._changed)
        self._watch(self.song, 'return_tracks', self._changed)
        if not self.sources:
            for token, binding in self.bindings.items():
                binding.end_gestures()
                self._remove_status(token)
            self.bindings, self.structure_dirty = {}, False
            return
        tracks, by_token, by_name = self._tracks(), {}, {}
        parameter_budget = 32768
        for index, track in enumerate(tracks, 1):
            self._watch(track, 'devices', self._changed)
            self._watch(track, 'name', self._changed)
            by_name.setdefault(text_type(track.name), []).append((track, index))
            for device in self._walk_devices(track.devices):
                if parameter_budget <= 0:
                    continue
                for parameter in device.parameters:
                    parameter_budget -= 1
                    if parameter_budget < 0:
                        break
                    name = text_type(getattr(parameter, 'original_name', parameter.name))
                    if not name.startswith(RUNTIME_PREFIX):
                        name = text_type(parameter.name)
                    if name.startswith(RUNTIME_PREFIX):
                        token = name[len(RUNTIME_PREFIX):]
                        if TOKEN.match(token):
                            by_token.setdefault(token, []).append((track, device, index))
                            # One DCC-I processor has one private endpoint; its
                            # 128 automation slots follow it and need no scan.
                            break
        owner_names = {}
        for identity, name, pid in self.sources.values():
            if pid == self.pid:
                owner_names[name] = owner_names.get(name, 0) + 1
        new_bindings = {}
        for token, source in self.sources.items():
            identity, name, pid = source
            matches = by_token.get(token, [])
            # Exact runtime UUID is preferred, so duplicate names and racks
            # remain safe. Old Live configurations may omit unconfigured plug-in
            # parameters: permit a unique full-name fallback only in OUR pid.
            if not matches and pid == self.pid and owner_names.get(name) == 1 and len(by_name.get(name, [])) == 1:
                track, index = by_name[name][0]
                matches = [(track, None, index)]
            if len(matches) != 1:
                continue
            track, device, index = matches[0]
            old = self.bindings.get(token)
            if old is not None and old.track == track and old.device == device and old.identity == identity:
                binding = old
                binding.index = index
            else:
                if old is not None:
                    old.end_gestures()
                self.nonce += 1
                binding = Binding(track, device, identity, self.nonce, index, track == self.song.master_track)
                request = self._request(token, self.clock())
                if request is not None:
                    binding.acknowledged = request[2]  # consume old requests on first bind
            new_bindings[token] = binding
            def feedback_changed(current=binding):
                current.dirty = True
            self._watch(track.mixer_device.volume, 'value', feedback_changed)
            self._watch(track.mixer_device.panning, 'value', feedback_changed)
            self._watch(track.mixer_device.volume, 'is_enabled', feedback_changed)
            self._watch(track.mixer_device.panning, 'is_enabled', feedback_changed)
            self._watch(track.mixer_device, 'panning_mode', feedback_changed)
            if not binding.is_master:
                self._watch(track, 'solo', feedback_changed)
                self._watch(track, 'mute', feedback_changed)
        for token, binding in self.bindings.items():
            if token not in new_bindings:
                binding.end_gestures()
                self._remove_status(token)
        self.bindings, self.structure_dirty = new_bindings, False

    @staticmethod
    def _normalized(parameter):
        low, high = float(parameter.min), float(parameter.max)
        if not high > low:
            raise ValueError('Invalid Live parameter range')
        value = (float(parameter.value) - low) / (high - low)
        if not finite(value) or not 0 <= value <= 1:
            raise ValueError('Invalid Live parameter value')
        return value

    def _feedback(self, binding):
        track, mixer = binding.track, binding.track.mixer_device
        volume, pan = mixer.volume, mixer.panning
        position = self._normalized(volume)
        db = parse_db(volume.str_for_value(volume.value))
        panning = self._normalized(pan) * 2 - 1
        capabilities = 16  # track selection
        if getattr(volume, 'is_enabled', True):
            capabilities |= 1
        if getattr(pan, 'is_enabled', True) and getattr(mixer, 'panning_mode', 0) == 0:
            capabilities |= 2
        solo = mute = 0
        if not binding.is_master:
            capabilities |= 12
            solo, mute = int(bool(track.solo)), int(bool(track.mute))
        default = getattr(volume, 'default_value', None)
        default = -1.0 if default is None else (float(default) - volume.min) / (volume.max - volume.min)
        if not finite(default) or not -1 <= default <= 1:
            default = -1.0
        return position, db, panning, solo, mute, capabilities, default

    @staticmethod
    def _write_parameter(parameter, normalized):
        if not getattr(parameter, 'is_enabled', True):
            return
        value = parameter.min + normalized * (parameter.max - parameter.min)
        if abs(parameter.value - value) > 0.000001:
            parameter.value = value

    def _apply(self, binding, r, capabilities):
        if r[2] <= binding.acknowledged:
            return
        # Consume stale requests, including a saved request from a previous
        # script connection. It must never become a mixer movement on reconnect.
        binding.acknowledged = r[2]
        if r[4] != binding.identity or r[5] != binding.nonce:
            binding.end_gestures()
            return
        track, mixer, mask, linked = binding.track, binding.track.mixer_device, r[6], r[7]
        if mask & 16:
            self.song.view.selected_track = track
        if not linked:
            binding.end_gestures()
            return
        gestures = r[8] & capabilities & 3
        for bit, parameter in ((1, mixer.volume), (2, mixer.panning)):
            if (binding.gestures & bit) != (gestures & bit):
                method = getattr(parameter, 'begin_gesture' if gestures & bit else 'end_gesture', None)
                if method is not None:
                    method()
        binding.gestures = gestures
        for bit, parameter, normalized in ((1, mixer.volume, r[10]), (2, mixer.panning, (r[11] + 1) * 0.5)):
            if mask & bit and capabilities & bit:
                discrete = not gestures & bit
                begin, end = getattr(parameter, 'begin_gesture', None), getattr(parameter, 'end_gesture', None)
                if discrete and begin is not None:
                    begin()
                try:
                    self._write_parameter(parameter, normalized)
                finally:
                    if discrete and end is not None:
                        end()
        if mask & 4 and capabilities & 4 and bool(track.solo) != bool(r[12]):
            track.solo = bool(r[12])
        if mask & 8 and capabilities & 8 and bool(track.mute) != bool(r[13]):
            track.mute = bool(r[13])

    def _publish(self, token, binding, now):
        r = self._request(token, now)
        if r is None:
            binding.end_gestures()
            self._remove_status(token)
            return
        changed = r[2] > binding.acknowledged and r[4] == binding.identity and r[5] == binding.nonce and r[7] and r[6] & 15
        if changed or binding.dirty or binding.feedback is None or now < binding.last_feedback or now - binding.last_feedback >= 500:
            binding.feedback, binding.last_feedback, binding.dirty = self._feedback(binding), now, False
        values = binding.feedback
        self._apply(binding, r, values[5])
        # Read back the actual host values after writes. No requested-value
        # echo can masquerade as completed fader feedback.
        if changed:
            binding.feedback, binding.last_feedback, binding.dirty = self._feedback(binding), now, False
        position, db, pan, solo, mute, capabilities, default = binding.feedback
        content = (binding.acknowledged, binding.identity, binding.nonce, binding.index,
                   position, db, pan, solo, mute, capabilities, default)
        if content != binding.last_data or now - binding.last_write >= 500:
            data = STATUS.pack(MAGIC, VERSION, now, binding.acknowledged, binding.identity, binding.nonce,
                               binding.index, 1, position, db, pan, solo, mute, capabilities, default, 0)
            write_atomic(os.path.join(self.root, token + '.status'), data, self.suffix)
            binding.last_data, binding.last_write = content, now

    def _remove_status(self, token):
        try:
            os.unlink(os.path.join(self.root, token + '.status'))
        except OSError:
            pass

    def tick(self):
        if self.closed:
            return
        now = self.clock()
        if 0 <= now - self.last_tick < 40:
            return
        self.last_tick = now
        try:
            if now < self.last_scan or now - self.last_scan >= 500:
                self._scan_sources(now)
            if self.structure_dirty:
                self._rebuild()
            for token, binding in list(self.bindings.items()):
                try:
                    self._publish(token, binding, now)
                except (RuntimeError, AttributeError, ValueError, IOError, OSError):
                    binding.end_gestures()
                    self._remove_status(token)
                    self.structure_dirty = True
        except (RuntimeError, AttributeError, ValueError, IOError, OSError) as error:
            if now - self.last_warning >= 5000:
                self.log('DCC-I Link: ' + text_type(error))
                self.last_warning = now

    def close(self):
        if self.closed:
            return
        self.closed = True
        self._clear_listeners()
        for token, binding in self.bindings.items():
            binding.end_gestures()
            self._remove_status(token)
        self.bindings, self.sources = {}, {}
        self.info_cache, self.request_cache = {}, {}
        if _owners.get((self.root, self.pid)) is self:
            del _owners[(self.root, self.pid)]
