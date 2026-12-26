# SPDX-License-Identifier: GPL-3.0-or-later
"""gettext for the messages people read (prompts, permission descriptions, summaries). Validator messages stay in
English on purpose: they are shared with the JavaScript host and quoted in bug reports."""

import gettext
import os

_t = gettext.translation("pulsar-widgetkit", localedir=os.environ.get("PULSAR_WIDGETKIT_LOCALEDIR"), fallback=True)
_ = _t.gettext
