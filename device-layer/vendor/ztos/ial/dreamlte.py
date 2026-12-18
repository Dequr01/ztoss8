"""ztOSIAL backends for Samsung Galaxy S8 (dreamlte, Exynos 8895)."""

import os
import pathlib
import subprocess

from ztos_ial.backends import Backend, NotSupported, exists, read, read_int
from ztos_ial.backends.generic import IIO, Sensors as GenericSensors, Sleep as GenericSleep


class Sleep(GenericSleep):
    """Suspend to idle (s2idle) with logind inhibitor delegation."""
    interface = 'Sleep1'

    def props(self):
        data = super().props()
        if not data.get('Method'):
            data['Method'] = 's2idle'
        return data


class Sensors(GenericSensors):
    """BCM4773 SSP IIO sensors: accel, gyro, magn, pressure, light, proximity."""
    interface = 'Sensors1'

    def _devices(self):
        found = super()._devices()
        for device in sorted(pathlib.Path(IIO).glob('iio:device*')):
            names = {p.name for p in device.iterdir()}
            if {'in_anglvel_x_raw', 'in_anglvel_y_raw', 'in_anglvel_z_raw'} <= names:
                found.setdefault('gyroscope', device)
            if 'in_pressure_raw' in names:
                found.setdefault('pressure', device)
        return found

    def m_Read(self, sensor):
        device = self._devices().get(sensor)
        if device is None:
            raise NotSupported(sensor)
        if sensor == 'gyroscope':
            scale = float(read(device / 'in_anglvel_scale', '1') or 1)
            return [read_int(device / f'in_anglvel_{a}_raw') * scale for a in 'xyz']
        if sensor in ('pressure', 'barometer'):
            scale = float(read(device / 'in_pressure_scale', '1') or 1)
            # Kernel pressure_scale is kPa/LSB; return hPa.
            return [read_int(device / 'in_pressure_raw') * scale * 10.0]
        return super().m_Read(sensor)


class Modem(Backend):
    """Shannon 355 modem via ztoscorenetworkingd (/run/ztoscorenetworking/status)."""
    interface = 'Modem1'
    poll_s = 5
    STATUS = '/run/ztoscorenetworking/status'
    CTL = '/run/ztoscorenetworking.ctl'

    def _status(self):
        data = {}
        text = read(self.STATUS)
        if not text:
            return data
        for line in text.splitlines():
            if '=' in line:
                k, v = line.split('=', 1)
                data[k.strip()] = v.strip()
        return data

    def available(self):
        return exists('/dev/umts_ipc0') or exists(self.STATUS)

    def props(self):
        st = self._status()
        present = self.available()
        if not st:
            return {
                'Present': present,
                'Powered': False,
                'SimState': 'absent',
                'Operator': '',
                'Signal': 0,
                'Technology': '',
                'Registration': 'none',
                'DataEnabled': False,
                'DataConnected': False,
                'CallState': 'idle',
                'CallNumber': '',
            }
        bars = int(st.get('bars', '-1') or -1)
        signal = max(0, min(100, bars * 25)) if bars >= 0 else 0
        airplane = st.get('airplane', '0') == '1'
        return {
            'Present': present,
            'Powered': present and not airplane,
            'SimState': st.get('sim', 'absent') or 'absent',
            'Operator': st.get('operator', ''),
            'Signal': signal,
            'Technology': st.get('tech', ''),
            'Registration': st.get('registered', 'none') or 'none',
            'DataEnabled': st.get('data_on', '0') == '1',
            'DataConnected': st.get('data', '0') == '1',
            'CallState': st.get('call', 'idle') or 'idle',
            'CallNumber': st.get('call_number', ''),
        }

    def _send_ctl(self, cmd):
        if not exists(self.CTL):
            raise NotSupported('modem control FIFO unavailable')
        fd = os.open(self.CTL, os.O_WRONLY | os.O_NONBLOCK)
        try:
            os.write(fd, (cmd.strip() + '\n').encode())
        finally:
            os.close(fd)

    def m_SetPowered(self, powered):
        self._send_ctl('airplane off' if powered else 'airplane on')

    def m_SetDataEnabled(self, enabled):
        self._send_ctl('data on' if enabled else 'data off')

    def m_Dial(self, number):
        self._send_ctl(f'dial {number}')

    def m_Answer(self):
        self._send_ctl('answer')

    def m_Hangup(self):
        self._send_ctl('hangup')

    def m_SendSms(self, number, text):
        self._send_ctl(f'sms {number} {text}')


class CallAudio(Backend):
    """Voice call audio routing on card 0 (dream: CS47L93 + MAX98506)."""
    interface = 'CallAudio1'
    _TO_ALSA = {'earpiece': 'Earpiece', 'speaker': 'Speaker', 'headset': 'Headphones'}
    _FROM_ALSA = {'Earpiece': 'earpiece', 'Speaker': 'speaker', 'Headphones': 'headset'}

    def __init__(self, config, manifest):
        super().__init__(config, manifest)
        self._muted = False

    def _current_route(self):
        try:
            out = subprocess.check_output(
                ['amixer', '-c', '0', 'sget', 'Output'],
                text=True, stderr=subprocess.DEVNULL, timeout=2
            )
            for line in out.splitlines():
                line = line.strip()
                if line.startswith('Item0:'):
                    val = line.split(':', 1)[1].strip().strip("'\"")
                    return self._FROM_ALSA.get(val, 'speaker')
        except Exception:
            pass
        return 'speaker'

    def available(self):
        return exists('/proc/asound/card0')

    def props(self):
        return {
            'Route': self._current_route(),
            'Routes': ['earpiece', 'speaker', 'headset'],
            'Muted': self._muted,
        }

    def m_SetRoute(self, route):
        target = self._TO_ALSA.get(route)
        if not target:
            raise NotSupported(route)
        subprocess.check_call(
            ['amixer', '-c', '0', 'sset', 'Output', target],
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=2
        )

    def m_SetMuted(self, muted):
        self._muted = bool(muted)


class AudioDevice(Backend):
    """ALSA sound card 0 status (Exynos 8895 ABOX + CS47L93 + MAX98506)."""
    interface = 'AudioDevice1'

    def available(self):
        return exists('/proc/asound/card0')

    def props(self):
        card_id = read('/proc/asound/card0/id', 'dream') or 'dream'
        return {
            'SpeakerProtection': False,
            'Calibrated': True,
            'AmpHealthy': self.available(),
            'Details': {
                'card': card_id,
                'codec': 'cs47l93',
                'speaker_amp': 'max98506',
                'dsp': 'exynos8895-abox',
            },
        }


class Accel(Backend):
    interface = 'Accel1'

    def available(self):
        return False

    def props(self):
        return {'Engine': 'cpu', 'Available': False, 'DevicePath': ''}
