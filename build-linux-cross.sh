#!/usr/bin/env bash
# Builds bin/x64/HybridBob.dll on Linux: clang targeting the MSVC ABI, with the
# MSVC SDK that cargo-xwin (or xwin) unpacks. MinGW cannot be used, because the
# AviSynth C++ interface relies on the MSVC ABI.
# Also needs nasm, for the assembler code of mvtools.
#   ./build-linux-cross.sh     XWIN=<SDK folder> LLVM=<llvm bin folder> NASM=<nasm> to override
set -euo pipefail
cd "$(dirname "$0")"
XWIN="${XWIN:-$HOME/.cache/cargo-xwin/xwin}"
if [ -z "${LLVM:-}" ]; then
  LLVM="$(dirname "$(readlink -f "$(command -v clang)")")"
fi
NASM="${NASM:-nasm}"
OBJ=obj DLL=bin/x64/HybridBob.dll
mkdir -p "$OBJ" "$(dirname "$DLL")"
# No contraction into FMA, so that the result does not depend on the compiler.
CL=("$LLVM/clang" --driver-mode=cl --target=x86_64-pc-windows-msvc /nologo /std:c++17 /O2 /MT /EHsc /w
  /DNDEBUG /DWIN32 /D_WINDOWS /DINTEL_INTRINSICS /D_CRT_SECURE_NO_WARNINGS /clang:-ffp-contract=off
  /Iinclude
  /imsvc "$XWIN/crt/include" /imsvc "$XWIN/sdk/include/ucrt"
  /imsvc "$XWIN/sdk/include/um" /imsvc "$XWIN/sdk/include/shared")
compile() { # compile <source>
  local src=$1 opt=()
  local obj="$OBJ/$(echo "${src#src/}" | tr / _).obj"
  [ "$obj" -nt "$src" ] && [ -z "$(find "$(echo "$src" | cut -d/ -f1-2)" src/*.h include -name '*.h*' -newer "$obj" -print -quit)" ] && return
  case "$src" in
    src/mvtools/*) opt=(/Isrc/mvtools /DNOMINMAX /DAVS_linkage=mvtools_AVS_linkage) ;;
    src/masktools/*) opt=(/Isrc/masktools/masktools /DNOMINMAX /DAVS_linkage=masktools_AVS_linkage) ;;
    src/rgtools/*) opt=(/Isrc/rgtools /DNOMINMAX /DAVS_linkage=rgtools_AVS_linkage) ;;
    src/nnedi3/*) ;;
    *) opt=(/DNOMINMAX) ;;
  esac
  case "$src" in
    *_ssse3.cpp) opt+=(/clang:-mssse3) ;;
    *_sse41.cpp) opt+=(/clang:-msse4.1) ;;
    *_avx.cpp) opt+=(/clang:-mavx) ;;
    *_avx2.cpp) opt+=(/clang:-mavx2 /clang:-mfma) ;;
  esac
  # the 16 byte compare and swap of the lock free pools, which MSVC always has
  case "$src" in src/mvtools/*) opt+=(/clang:-mcx16) ;; esac
  "${CL[@]}" "${opt[@]}" /c "$src" "/Fo$obj"
}
fail=0
while read -r f; do
  while [ "$(jobs -rp | wc -l)" -ge "${JOBS:-3}" ]; do wait -n || fail=1; done
  compile "$f" &
done < <(find src -name '*.cpp' | sort)
while [ -n "$(jobs -rp)" ]; do wait -n || fail=1; done
wait
[ $fail = 0 ]
for f in src/nnedi3/*.asm; do
  "$LLVM/llvm-ml" -m64 /nologo /c "/Fo$OBJ/$(basename "$f" .asm).asm.obj" "$f"
done
for f in src/mvtools/asm/*.asm; do
  # as in mvtools.vcxproj
  case "$f" in
    */Bilinear_x64.asm|*/fdct_mmx_x64.asm) def=(-DNO_PREFIX) ;;
    */Overlap-a.asm|*/Variance-a.asm) def=(-DNO_FUNCTION_PREFIX -DHIGH_BIT_DEPTH=0 -DBIT_DEPTH=8) ;;
    *) def=(-Dprivate_prefix=x264 -DHIGH_BIT_DEPTH=0 -DBIT_DEPTH=8) ;;
  esac
  "$NASM" -f win64 -DARCH_X86_64=1 "${def[@]}" -w-macro-params-legacy \
    -i src/mvtools/asm/include/ -i src/mvtools/asm/ -o "$OBJ/mvtools_asm_$(basename "$f" .asm).obj" "$f"
done
"$LLVM/llvm-rc" /nologo "/fo$OBJ/weights.res" src/nnedi3/weights.rc
"$LLVM/lld-link" /nologo /dll "/out:$DLL" "$OBJ"/*.obj "$OBJ/weights.res" /opt:ref "/map:$OBJ/HybridBob.map" \
  "/libpath:$XWIN/crt/lib/x86_64" "/libpath:$XWIN/sdk/lib/ucrt/x86_64" "/libpath:$XWIN/sdk/lib/um/x86_64" \
  kernel32.lib user32.lib advapi32.lib /noimplib
