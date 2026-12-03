# Third-party code and data in the NAM block

The NAM block's network code (`t3k/nam_a2lite.c`, `t3k/nam_a2lite.h`, unchanged) is from **tone3000/embedded**
(https://github.com/tone-3000/embedded, version 2.0.0, Cortex-M7 A2-Lite engine), MIT licence (`t3k/LICENSE-tone3000`).
The app's converter (`src/gp100mods/nam/convert.py`: checks, float model, calibration signal, output level) is adapted from the tools of
**OpenGP5/NAM-Loader** (https://github.com/OpenGP5/NAM-Loader), MIT licence.
The licence texts follow.

## NAM-Loader

MIT License

Copyright (c) 2026 the NAM Loader contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

## tone3000/embedded

MIT License

Copyright (c) 2026 TONE3000

(The full text is in `t3k/LICENSE-tone3000`, the same as the two above.)
