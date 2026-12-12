"""Pingouin statistical reliability modules."""

from .config import options, set_default_options
from .reliability import cronbach_alpha, intraclass_corr

set_default_options()

__all__ = ["intraclass_corr", "cronbach_alpha", "options", "set_default_options"]
