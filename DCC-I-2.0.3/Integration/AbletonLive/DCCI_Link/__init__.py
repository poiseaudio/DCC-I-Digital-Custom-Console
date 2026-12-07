# Copyright (c) 2026 Poise Audio. DCC-I 1.0.3 control-surface adapter.
# Python 2.7 (Live 10) and Python 3 (Live 11-12). No external packages.
from __future__ import absolute_import
from .surface import DCCILinkSurface


def create_instance(c_instance):
    return DCCILinkSurface(c_instance)
