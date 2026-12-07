from __future__ import absolute_import, unicode_literals

# Use Live's bundled framework; never distribute or replace Ableton's code.
# _Framework is present in Live 10, 11 and 12, unlike the newer v3 framework.
from _Framework.ControlSurface import ControlSurface
from .bridge import Bridge


class DCCILinkSurface(ControlSurface):
    def __init__(self, c_instance):
        self._dcci_bridge = None
        ControlSurface.__init__(self, c_instance)
        self._dcci_bridge = Bridge(self.song(), log=self.log_message)
        self.log_message('DCC-I Link 1.0.3: ready; no MIDI ports are required.')

    def update_display(self):
        ControlSurface.update_display(self)
        if self._dcci_bridge is not None:
            self._dcci_bridge.tick()

    def disconnect(self):
        if self._dcci_bridge is not None:
            self._dcci_bridge.close()
            self._dcci_bridge = None
        ControlSurface.disconnect(self)
