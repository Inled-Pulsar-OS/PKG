"""
Internationalization for FlyDrop: standard gettext, English text is the msgid.
Catalogues: /usr/share/locale/<lang>/LC_MESSAGES/flydrop.mo (built from po/*.po).
Falls back to the English text when there is no catalogue.
"""

import gettext

_t = gettext.translation("flydrop", fallback=True)
_ = _t.gettext
ngettext = _t.ngettext
pgettext = _t.pgettext
