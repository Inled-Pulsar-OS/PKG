"""Tiny state machine for the cast session."""

IDLE, CONNECTING, CASTING, ERROR = "idle", "connecting", "casting", "error"

_ALLOWED = {
    IDLE: {CONNECTING},
    CONNECTING: {CASTING, ERROR, IDLE},
    CASTING: {IDLE, ERROR},
    ERROR: {IDLE, CONNECTING},
}


class StateMachine:
    def __init__(self, on_change=None):
        self.state = IDLE
        self.device = ""
        self.message = ""
        self.on_change = on_change

    def to(self, state, device=None, message=""):
        """Transition; returns True if anything observable changed. Illegal moves raise ValueError."""
        if state not in _ALLOWED:
            raise ValueError("unknown state %r" % state)
        if device is None:
            device = "" if state == IDLE else self.device
        if state == self.state:
            changed = (device, message) != (self.device, self.message)
        elif state in _ALLOWED[self.state]:
            changed = True
        else:
            raise ValueError("illegal transition %s -> %s" % (self.state, state))
        self.state, self.device, self.message = state, device, message
        if changed and self.on_change:
            self.on_change(state, device, message)
        return changed

    @property
    def busy(self):
        return self.state in (CONNECTING, CASTING)
