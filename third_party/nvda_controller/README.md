# NVDA controller interface

The IDL and ACF files come from [NVDA at 732d1ce](https://github.com/nvaccess/nvda/tree/732d1ce/nvdaHelper/interfaces/nvdaController).
NV Access distributes them under the [GNU LGPL 2.1](LICENSE). The IDL has one trailing space removed.

The Windows SDK compiles the interface into an RPC client during the build. BP Align calls NVDA's speech and braille functions without a separate controller DLL.
