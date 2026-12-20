# Third-party licenses — GUTTA SLICER v1.0.13

GUTTA SLICER's real-words caption reader uses:

- **whisper.cpp** (ggml-org), pinned commit
  `c331e9ca30b539cb5104150cabd654b6d6cd011c` — MIT License.
- **ggml** (bundled with whisper.cpp) — MIT License.
- **OpenAI Whisper** base model weights, converted to ggml format
  (`ggml-base-q5_1.bin`, multilingual, sha256
  `422f1ae452ade6f30a004d7e5c6a43195e4433bc370bf23fac9cc591f01a8898`)
  — MIT License (OpenAI Whisper code and weights are MIT-licensed).

MIT License

Copyright (c) 2023-2026 The ggml authors
Copyright (c) 2022 OpenAI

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

The word reading runs 100% on your computer. No audio is uploaded,
no network is used by the plugin.
