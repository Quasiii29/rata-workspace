# Changelog

All notable changes to **Rata Workspace** are documented in this file.
This project adheres to [Semantic Versioning](https://semver.org/).

## [0.3.0] - 2026-12-04

### Added
- **RataLoop (Phase 3 — Control Systems Workspace, `src/ui/ui_rataloop.c`, `src/ui/ui_rataloop_canvas.c`, `src/ui/ui_rataloop_circuit.c`, `src/ui/ui_rataloop_freq.c`)**:
  - **Digital-FSM-Inspired Interactive `G` & `H` Block-Diagram Canvas (`src/engines/ctrl_diagram.c`)**: drag-and-drop visual block-diagram graph editor supporting Reference Input $R(s)$, Summing Junctions $\Sigma$ (`+` / `−` polarity toggle), Pickoff nodes, Transfer-Function Blocks $[G_i(s)]$ / $[H_i(s)]$ / $[C_i(s)]$, Output $Y(s)$, right-drag / Shift+drag wiring with draggable curved feedback/feedforward Bézier handles, right-click quick-create popup, and exact rational-polynomial linear-system reduction $(I - W(s))X(s) = B(s)$ computing both overall $T(s) = Y(s)/R(s)$ and loop-break return ratio $L(s)$.
  - **Interactive `s`-Domain Electrical Circuit -> $G(s)$ Builder (`src/engines/ctrl_circuit.c`)**: schematic node-and-branch builder with vector IEEE schematic symbols (`R`, `C`, `L`, `Wire`, `Ideal Op-Amp` with local `V+` grounds, `Armature DC Motor` speed/position transducer, `Vin`, `Vout`, `GND`), SI value parsing (`10k`, `100n`, `4.7u`, `22m`), textbook EE presets (`RC Low-Pass`, `Series RLC`, `Passive Lead`, `Op-Amp Lead`, `Op-Amp PID`, `DC Motor`), frequency-scaled Modified Nodal Analysis $(G + s E)X(s) = B$ solving arbitrary networks to exact rational $G_{\text{circ}}(s) = V_{\text{out}}(s)/V_{\text{in}}(s)$, and live `[CKT]` block linking directly inside `G` & `H` control loops.
  - **Transfer-Function, ZPK, State-Space, Spec Synthesis & Block Netlist Engines (`src/engines/ctrl_sys.c`, `src/engines/ctrl_block.c`)**: Faddeev–LeVerrier <-> Controllable Canonical state-space conversion, 2nd-order `%OS` / $T_s$ synthesis, scaled monic Euclidean polynomial GCD `ctrl_tf_minreal` (exact cancellation even on repeated roots), and multi-statement block-reduction netlist parser.
  - **Time, Frequency, Root-Locus & Routh/SSE Analysis (`src/engines/ctrl_response.c`)**: exact scaling-and-squaring matrix-exponential unit step & impulse responses ($t_r, t_p, \%OS, T_s, y_{\text{ss}}$), log-frequency Bode Magnitude & analytic-sheet unwrapped Phase with worst-case Gain & Phase margins, equal-aspect polar Nyquist contour with $j\omega$-axis RHP indentation & Cauchy $Z = N + P$ encirclement verdict, continuous branch-matched Evan's Root Locus $1 + K L(s) = 0$ with live gain $K$, and Routh–Hurwitz array (including $+\epsilon$ first-column zero shift and $dA(s)/ds$ all-zero row handling) paired with Unity-Feedback Steady-State Error ($K_p, K_v, K_a, e_{\text{ss}}$ & Final Value Theorem stability guard).
  - `[rataloop]` `.rata` project file persistence (saving full block-diagram graphs and circuit schematics), textbook ground-truth unit suite (`tests/test_rataloop.c`), and `fuzz_ctrl_block` fuzz harness.

### Changed
- **Derivation Sheet Badges (`src/ui/ui_ratacalc.c`)**: enforced minimum badge width and centered short result strings so narrow single-character badges (such as `"1"`) render crisply across RataCalc and RataLoop.

## [0.2.0] - 2026-12-02

### Added
- **RataCalc (Phase 2 — Comms & EE Solver Workspace, `src/ui/ui_ratacalc.c`, `src/ui/ui_ratacalc_digital.c`)**:
  - Shared `Given -> Formula -> Substitution -> Result` derivation sheet (`RataCalcSheet`) with SI engineering prefix formatting (`f`..`T`) and right-aligned result badges that elide long headers cleanly.
  - **EE Workbench (`src/engines/calc_steps.c`)**: multi-statement variable-binding EE scratchpad (`;` and `\n` separators, `#` and `//` comments stripped before `;` split, exact 2019 SI constants `c`, `k_B`, `q_e`, `eta0`, `T0`, reserved `pi`/`e` protection) paired with an RF power (`dBm`/`dBW`/`W`/`V_rms`/`V_pk`), Johnson–Nyquist thermal noise ($N_0 = k_B T_{\text{sys}}$), and Noise Figure ($T_e = T_0(F - 1)$) solver.
  - **Analog Modulation (`src/engines/comms_analog.c`)**: `AM DSB-LC`, `DSB-SC`, `SSB-USB`, `FM`, and `PM` solver with pure-C11 symmetric midpoint Bessel quadrature `comms_bessel_jn`, overmodulation detection ($\mu > 1$), Carson & 99% Bessel energy bandwidths, carrier/sideband power efficiency, waveforms, and stem spectra.
  - **RF Link Budget (`src/engines/comms_analog.c`)**: Friis free-space and log-distance path loss, wavelength, EIRP, received power $P_r$, $C/N_0$, SNR, $E_b/N_0$, sensitivity $P_{r,\min}$, fade margin, `km`-formatted $d_{\max}$, and link power cascade plots.
  - **Quantization, TDM PCM & Baseband Line Codes (`src/engines/comms_digital.c`)**: uniform mid-riser staircase & quantization error, sinusoidal/uniform & $\mu$-law companding SQNR, overload warnings, TDM PCM bit rate & Nyquist bandwidth, plus `Unipolar NRZ`, `Polar NRZ`, `Unipolar RZ`, `Bipolar AMI`, and `Manchester` waveforms and continuous PSDs.
  - **AWGN BER & Matched Filter (`src/engines/comms_digital.c`)**: bidirectional `Eb/N0 <-> BER` solver via bisection across `BPSK`, `QPSK`, coherent/non-coherent `BFSK`, `DBPSK`, `16-QAM`, and `64-QAM` with waterfall curves, plus optimal AWGN matched filter ($E_s$, causal $h_{\text{opt}}(t) = s(T - t)$, Simpson-quadrature correlator $y(t)$, $\text{SNR}_{\max} = 2 E_s / N_0$) for Rectangular, Half-Sine, Triangular, and Raised-Cosine pulses.
  - **Shannon–Hartley Capacity (`src/engines/comms_digital.c`)**: bidirectional `Solve C` / `Solve SNR` / `Solve BW` solver and bandwidth-efficiency plane ($\eta = R_b/B$ vs $(E_b/N_0)_{\min}$ with $-1.5917\,\text{dB}$ wideband limit).
  - `[ratacalc]` `.rata` project file persistence, textbook ground-truth unit suite (`tests/test_ratacalc.c`), and `fuzz_calc_notebook` fuzz harness.

### Changed
- **Vector Formula Symbols (`src/ui/ui_formula.c`)**: added crisp vector strokes and exact widths for `\alpha`, `\beta`, `\gamma`, `\varepsilon`, `\eta`, `\lambda`, `\rho`, and `\sigma` so subscripted/superscripted Greek symbols never fall back to ASCII text.
- **GitHub Repository Namespace (`Quasiii29/rata-workspace`) & Build Dependencies**: updated Windows signed release updater URLs (`src/app/app_updater.c`), Nix flake metadata, Inno Setup metadata, and documentation to `Quasiii29/rata-workspace`, and added `VERSION` prerequisites to incremental `Makefile` object rules.

## [0.1.3] - 2026-11-25

### Added
- **Bidirectional `x[n]` / `h[n]` / `y[n]` Convolution & Deconvolution (`src/engines/dsp_conv.c`, `src/ui/ui_ratawave_conv.c`)**: enter any two of `x[n]`, `h[n]`, and `y[n]` to solve for the third (`Solve y[n]`, `Solve h[n]`, `Solve x[n]`), or enter all three to verify `y[n] == (x * h)[n]` (`Verify`). Supports exact finite-support FIR deconvolution with automatic `n0` shift tracking, causal ascending-power IIR long division, and safe divergence clamping.
- **Direct Sample-List Signal Input (`src/engines/dsp_signal.c`)**: `dsp_signal_from_text` accepts comma/semicolon-separated sample vectors (e.g. `1, 2, 1` or `[1, -0.5, 0.25]`) alongside symbolic expressions across Signals, Convolution, FFT, and LTI tabs, plus one-click `Copy Solved -> Input`.

### Changed
- **Column-Snapped Sample Probing (`src/ui/ui_plot.c`)**: hovering anywhere above or below a signal's amplitude snaps directly onto the exact sample at that horizontal column (and snaps to nearby poles/zeros on Z-plane plots), highlighting the sample dot and displaying `n = k  x[n] = val` instead of raw empty-space cursor coordinates.

## [0.1.2] - 2026-11-25

### Added
- **Top Menu Bar (`File`, `View`, `Workspace`, `Help`)**: full-width Coffee Bean (`#261C16`) desktop menu bar with dropdown menus, keyboard shortcuts (`Ctrl+=` / `Ctrl+-` / `Ctrl+0` zoom, `Ctrl+B` sidebar toggle, `Ctrl+O` / `Ctrl+S` project open/save, `Alt+1..6` workspace switch), clickable top-right `View N%` scale indicator, and a dedicated `Project File Path...` dialog.
- **High-DPI & User-Controlled Viewing Scale**: automatic OS monitor content-scale detection (`GetWindowScaleDPI`) combined with user-selectable viewing scales (`75%`–`200%` presets and `±10%` steps under `View`), DPI-aware initial window sizing on High-DPI Windows 11 displays, `Camera2D` logical viewport scaling, and `ui_begin_scissor` physical-framebuffer clipping, persisted across sessions in `settings.rata`.
- **Embedded Lora Typography (`src/ui/ui_font_lora.c`, `vendor/lora/OFL.txt`)**: embedded SIL OFL 1.1 **Lora Regular** as the general UI font with trilinear GPU mipmapping and seamless glyph fallback to JetBrains Mono NL for Greek and mathematical symbols.

### Changed
- **Minimalist Warm Studio Theme (`src/ui/ui_theme.c`, `src/ui/ui_shell.c`, `src/ui/ui_widgets.c`)**: replaced high-saturation neon palette and boxy chrome with **Pale Oak** (`#E8DDCB`) text, **Coffee Bean** (`#261C16`) top bar, **Dark Khaki** (`#3F3C2E`) surfaces, low-saturation plot traces, underline workspace tabs (`ui_tab_bar`), subdued faders, and an uncluttered collapsible sidebar.

## [0.1.1] - 2026-11-25

### Added
- **Signed Windows Auto-Updater (`src/app/app_updater.c`, `src/engines/update_manifest.c`)**: background & CLI (`rata-workspace --update`) update checks over HTTPS via WinHTTP, verifying exact byte size, streaming FIPS 180-4 SHA-256 (`src/core/sha256.c`), and Ed25519 signatures (vendored Monocypher 4.0.3) before staging or silently launching the installer; non-blocking `"vX.Y.Z ready — Restart & update"` banner and save-before-restart prompt in the shell.
- **Release Signing Tool & Manifest Fuzzer**: pure-C11 `rata-sign` CLI (`tools/rata_sign.c`, `make sign-tool`) and `fuzz_update_manifest` fuzz harness.
- **Icon Generator Target**: committed pure-C11 icon generator (`tools/gen_icon.c`) under `make icons`.
- **MIT License**: added root `LICENSE` and bundled license metadata across Linux, Nix, and Windows packages.

### Changed
- **Windows GUI Subsystem & `PATH`**: linked `rata-workspace.exe` with `-mwindows` (no stray console window when launched from Start Menu/Explorer) while preserving piped stdout/stderr and attaching to parent PowerShell/cmd consoles for `--version`, `--help`, and `--update`; per-user Inno Setup installer now registers `{app}` in `HKCU\Environment\Path` and relaunches after silent upgrades.
- **Nyquist-Boundary Sampling (`src/engines/dsp_sampling.c`)**: explicitly detects $f \equiv 0$ and $f \equiv f_s/2 \pmod{f_s}$, reporting effective amplitude $A\cos(\phi)$ and unrecoverable phase in RataWave instead of `phi -> -phi`.
- **Nix Flake & `stable` Branch**: locked `flake.lock` against `nixos-26.05`, wrapped runtime `LD_LIBRARY_PATH` (`libGL`, X11 libs, `libngspice`) and `PATH` (`ghdl`), added `/nix/store` update guidance in the About dialog, and configured releases to fast-forward the `stable` branch (`github:Quasiii29/rata-workspace/stable`).

## [0.1.0] - 2026-11-23

### Added
- **Core Math (`src/core/`)**: alignment-safe bump arena allocator, explicit status codes, plain-struct complex math (`cplx`), ascending-power polynomials with overflow-safe Aberth–Ehrlich root finder, and radix-2 Cooley–Tukey + arbitrary-length Bluestein chirp-z FFT.
- **Parsers & Fuzz Harnesses (`src/engines/`, `fuzz/`)**: mathematical/EE expression parser (`delta`, `u`, `ramp`, `rect`, `tri`, normalized `sinc`, `sgn`, short-circuit `if`), versioned line-based `.rata` project files with forward-version detection, formula markup AST parser, and standalone/libFuzzer fuzz harnesses.
- **Shared Desktop Shell & Widgets (`src/ui/`)**: raylib + vendored raygui 4.0 shell with embedded OFL JetBrains Mono NL font (ASCII + Greek + math symbols), interactive linear/log/stem/pole-zero scientific plot widget, formula display widget, About dialog, `--version` CLI flag, per-user config storage (`$XDG_CONFIG_HOME/rata-workspace` on Linux, `%APPDATA%\RataWorkspace` on Windows), and six-workspace registry.
- **RataWave (Phase 1 — DSP Workspace)**:
  - Signal generator (expressions, primitives, piecewise presets, energy/power/RMS stats).
  - Discrete linear convolution with interactive animated step-by-step flip-and-shift playback.
  - DFT/FFT magnitude (linear/dB) and phase spectrum supporting both power-of-two and arbitrary transform lengths, windowing, log-frequency axis, and two-sided `fftshift`.
  - Z-transform pole-zero map (equal-aspect unit circle, origin poles/zeros, BIBO stability verdict), frequency response with unit-circle pole clamping warning, analytic group delay, and impulse/step/filtered LTI time responses.
  - Sampling & aliasing demo with exact phase negation (`phi -> -phi` in odd Nyquist zones) and Whittaker–Shannon sinc reconstruction.
  - FIR (windowed-sinc Type-I linear phase) and IIR (Butterworth and Chebyshev Type I via pre-warped Bilinear Transform) filter designer with one-click handoff to the LTI tab.
- **Packaging & CI**: Nix flake package/app (`nix profile install` / `nix run`), static-linked Windows 11 single-`.exe` + per-user Inno Setup installer + portable zip, static-raylib Linux release tarball with `make install`/`make uninstall`, SHA-256 verified CI builds, Xvfb UI smoke test, and automated tag-driven GitHub Releases.
