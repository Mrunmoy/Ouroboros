#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>
#
# GCC ThreadSanitizer rejects some mappings produced by high-entropy ASLR.
# Running with address-space randomisation off lets the sanitizer start.

exec setarch "$(uname -m)" -R "$@"
