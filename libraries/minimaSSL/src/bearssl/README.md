# BearSSL (part of it)

Unchanged files from [BearSSL](https://www.bearssl.org/) by Thomas Pornin,
MIT licence (`LICENSE.txt`). `COMMIT` names the exact git commit. Only
`config.h` and this file are ours.

The git version is used rather than release 0.6, because 0.6 has no RSA-PSS,
which TLS 1.3 requires.

Never edit these files here. To update, run `tools/update_bearssl.sh`.
