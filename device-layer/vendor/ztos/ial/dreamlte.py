"""ztOSIAL backend stubs for Samsung Galaxy S8 (dreamlte, Exynos 8895).
All vendor-specific interfaces are stubbed with TODOs for Phase 8.
"""

from ztos_ial.backends import Backend, NotSupported


class Sleep(Backend):
    interface = 'Sleep1'

    def available(self):
        return True

    def props(self):
        return {'Method': 's2idle', 'Enabled': True, 'State': 'awake', 'Inhibitors': []}

    def m_SetEnabled(self, enabled):
        pass  # s2idle is always available


class Sensors(Backend):
    interface = 'Sensors1'

    def available(self):
        return False  # TODO: Implement sensor hub / IIO sensors

    def props(self):
        return {'Available': []}


class Modem(Backend):
    interface = 'Modem1'

    def available(self):
        return False  # TODO: Implement Shannon modem support (last priority)

    def props(self):
        return {'Present': False, 'Powered': False, 'SimState': 'absent', 'Operator': '',
                'Signal': 0, 'Technology': '', 'Registration': 'none',
                'DataEnabled': False, 'DataConnected': False, 'CallState': 'idle', 'CallNumber': ''}


class CallAudio(Backend):
    interface = 'CallAudio1'

    def available(self):
        return False  # TODO: Implement voice call audio routing

    def props(self):
        return {'Route': 'earpiece', 'Routes': ['earpiece', 'speaker'], 'Muted': False}


class AudioDevice(Backend):
    interface = 'AudioDevice1'

    def available(self):
        return False  # TODO: Implement CS47L93 / MAX98506 / ABOX status

    def props(self):
        return {'SpeakerProtection': False, 'Calibrated': False, 'AmpHealthy': True, 'Details': {}}


class Accel(Backend):
    interface = 'Accel1'

    def available(self):
        return False  # TODO: No SCORE DSP on S8

    def props(self):
        return {'Engine': 'cpu', 'Available': False, 'DevicePath': ''}
