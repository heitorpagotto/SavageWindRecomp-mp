#!/usr/bin/env bash
set -euo pipefail

usage() {
    cat <<'USAGE'
Usage: bash build.sh [linux | windows [--game GAME_FOLDER | --app-only] | windows-portable]
With no arguments, choose a platform from the menu.
Linux: x86-64 AppImage via Podman, under build/dist/.
Windows: native UCRT64 build, under build/windows-local/.
         Default game folder: extracted/. Set JOBS to change the build job count.
Windows Portable: optimized release ZIP (PGO + ThinLTO when the installed Clang reads
         the bundled profile), under build/dist/. Extract it and run savagewind.exe; the
         start screen builds the game library from the player's own files. No game code inside.
USAGE
}

cd -- "$(dirname -- "${BASH_SOURCE[0]}")"

build_linux() {
    if (( $# )); then usage >&2; exit 2; fi
    case $(uname -s) in
        MSYS*|MINGW*)
            command -v wsl.exe >/dev/null || { echo 'Linux builds from Windows require WSL with Bash and Podman.' >&2; exit 1; }
            MSYS2_ARG_CONV_EXCL='*' exec wsl.exe --exec bash ./build.sh linux
            ;;
    esac
    if [[ $(uname -s) != Linux || $(uname -m) != x86_64 ]]; then
        echo 'Run this script on an x86-64 Linux host.' >&2
        exit 1
    fi
    if ! command -v podman >/dev/null; then
        echo 'Install Podman on the Linux host before running this script.' >&2
        exit 1
    fi

    if [[ -f extracted/romfs/Pack/Bootup.pack || -f runtime/game_place_table.inc ]]; then
        echo 'Use a source-only checkout for packaging. This checkout has game data used by the place table build.' >&2
        exit 1
    fi
    mkdir -p build

    base=localhost/savagewind-build:amd64
    image=localhost/savagewind-multiplayer-build:amd64
    podman build --arch amd64 -t "$base" -f tools/linux/Containerfile tools/linux
    podman build --arch amd64 -t "$image" -f - tools/linux <<'CONTAINERFILE'
FROM localhost/savagewind-build:amd64
RUN apt-get update && apt-get install -y --no-install-recommends libssl-dev zlib1g-dev \
    && rm -rf /var/lib/apt/lists/*
CONTAINERFILE

    # Mount only the output directory writable. Disable SELinux labels for this container so
    # the host checkout keeps its existing labels, including on Bazzite.
    podman run --rm -i --arch amd64 --userns=keep-id --security-opt label=disable \
        -v "$PWD:/src:ro" -v "$PWD/build:/src/build:rw" -w /src -e HOME=/tmp \
        "$image" bash -se <<'BUILD'
set -euo pipefail
prefix=/src/build/linux/x86_64/deps
CC=clang CXX=clang++ sh tools/build_multiplayer_deps.sh "$prefix"

# package.sh resolves the shared libraries by soname from this prefix.
openssl_libdir=$(pkg-config --variable=libdir openssl)
cp -L "$openssl_libdir/libssl.so.3" "$openssl_libdir/libcrypto.so.3" "$prefix/lib/"

bash tools/linux/gen_helper.sh x86_64
bash tools/linux/package.sh x86_64
BUILD
}

windows_tools_ready() {
    [[ ${MSYSTEM:-} == UCRT64 ]] || return 1
    local tool
    for tool in clang clang++ ld.lld make git cmake ninja windres pkg-config ldd curl; do
        command -v "$tool" >/dev/null || return 1
    done
    pkg-config --exists sdl3 libavformat libavcodec libavutil libswscale openssl shaderc vulkan zlib &&
        [[ -f /ucrt64/include/vulkan/vulkan.h ]] &&
        py -3.12 --version >/dev/null 2>&1 &&
        tools/venv/Scripts/python.exe -c 'import lz4, capstone, unicorn' >/dev/null 2>&1
}

build_windows() {
    case $(uname -s) in
        MSYS*|MINGW*) ;;
        *) echo 'Build Windows on an x86-64 Windows host using build.bat or Windows Bash.' >&2; exit 1 ;;
    esac
    local mode game_root build_dir gen_dir rtc_prefix probe_dir dependencies dependency
    mode=game
    game_root=extracted
    case "${1:-}" in
        --app-only) [[ $# == 1 ]] || { usage >&2; exit 2; }; mode=app ;;
        --game) [[ $# == 2 ]] || { usage >&2; exit 2; }; game_root=$2 ;;
        '') [[ $# == 0 ]] || { usage >&2; exit 2; } ;;
        *) usage >&2; exit 2 ;;
    esac

    if [[ $(uname -m) != x86_64 ]]; then
        echo 'The Windows build requires x86-64 MSYS2 UCRT64.' >&2
        exit 1
    fi
    if [[ $mode == game && $# == 0 && ! -f $game_root/exefs/main && -t 0 ]]; then
        printf 'BOTW 1.9.0 folder (leave blank for an app-only build): '
        IFS= read -r game_root || exit 1
        game_root=${game_root#\"}
        game_root=${game_root%\"}
        if [[ -z $game_root ]]; then mode=app; fi
    fi
    if [[ $mode == game ]]; then
        game_root=$(cygpath -u "$game_root")
        if [[ ! -f $game_root/exefs/main || ! -d $game_root/romfs ]]; then
            echo "Expected exefs/main and romfs/ in $game_root. Use --game to point at your BOTW 1.9.0 folder." >&2
            exit 1
        fi
        game_root=$(cd -- "$game_root" && pwd)
    fi

    if ! windows_tools_ready; then
        if [[ ${SAVAGEWIND_WINDOWS_SETUP_DONE:-} == 1 ]]; then
            echo 'Windows build prerequisites are still unavailable after setup. See docs/BUILD-windows.md.' >&2
            exit 1
        fi
        command -v powershell.exe >/dev/null || { echo 'Windows PowerShell is required for setup.' >&2; exit 1; }
        powershell.exe -NoProfile -ExecutionPolicy Bypass -File "$(cygpath -w tools/setup_windows.ps1)"
        export SAVAGEWIND_WINDOWS_SETUP_DONE=1
        export MSYSTEM=UCRT64 CHERE_INVOKING=1
        if [[ $mode == game ]]; then
            exec /c/msys64/usr/bin/bash.exe -l ./build.sh windows --game "$(cygpath -w "$game_root")"
        fi
        exec /c/msys64/usr/bin/bash.exe -l ./build.sh windows --app-only
    fi

    export JOBS=${JOBS:-8}
    export MP_RTC_PREFIX=build/multiplayer-deps
    rtc_prefix="$PWD/$MP_RTC_PREFIX"
    CC=clang CXX=clang++ sh tools/build_multiplayer_deps.sh "$rtc_prefix"
    export PATH="$rtc_prefix/bin:$PATH"
    build_dir=build/windows-local
    if [[ $mode == game ]]; then
        gen_dir="$build_dir/generated"
        tools/venv/Scripts/python.exe tools/gen.py all "$game_root/exefs" "$gen_dir" \
            --hle runtime/hle/hle_symbols.txt --locals
        make -j"$JOBS" B="$build_dir" GEN="$gen_dir"
        printf 'Game library: %s/swgame.dll\n' "$build_dir"
    else
        make -j"$JOBS" B="$build_dir" GEN="$build_dir/generated" \
            "$build_dir/savagewind.exe" "$build_dir/savagewind-config.exe"
    fi
    make B="$build_dir" stage-ui-fonts

    # Inspect the new executable away from previously staged DLLs so a rebuild picks up toolchain updates.
    probe_dir=$(mktemp -d "$build_dir/.dll-probe.XXXXXX")
    trap "$(printf 'rm -f -- %q; rmdir -- %q' "$probe_dir/savagewind.exe" "$probe_dir")" EXIT
    cp "$build_dir/savagewind.exe" "$probe_dir/"
    dependencies=$(ldd "$probe_dir/savagewind.exe")
    if [[ $dependencies != *'SDL3.dll => '* || $dependencies == *'not found'* ]]; then
        printf 'Could not resolve Windows runtime DLLs with the UCRT64 toolchain.\n%s\n' "$dependencies" >&2
        exit 1
    fi
    while IFS= read -r dependency; do
        case "$dependency" in
            /ucrt64/bin/*|"$rtc_prefix"/bin/*)
                [[ ${dependency##*/} == vulkan-1.dll ]] || cp -f -- "$dependency" "$build_dir/"
                ;;
        esac
    done < <(sed -n 's/^.* => \(.*\) (0x[[:xdigit:]]*)$/\1/p' <<<"$dependencies")

    # The setup screen builds the game library locally when it opens a player's extracted files.
    PYINSTALLER_CONFIG_DIR="$PWD/build/pyinstaller-cache" make gen-helper
    ZIG_TARGET=x86_64-windows bash tools/fetch_zig.sh
    mkdir -p "$build_dir"/{swgen,zig,gamelib-src}
    cp -R build/helper/swgen/. "$build_dir/swgen/"
    cp -R build/zig/. "$build_dir/zig/"
    cp runtime/cpu.h runtime/simd.h runtime/simd_fp.h runtime/simd_softfma.h runtime/gamelib.h \
        tools/gamelib_entry.c runtime/hle/hle_symbols.txt "$build_dir/gamelib-src/"

    printf 'Windows executable: %s/savagewind.exe\n' "$build_dir"
    printf 'Runtime DLLs, UI fonts and game setup tools staged next to savagewind.exe.\n'
}

build_windows_portable() {
    (( $# == 0 )) || { usage >&2; exit 2; }
    case $(uname -s) in
        MSYS*|MINGW*) ;;
        *) echo 'Build the Windows portable ZIP on an x86-64 Windows host using build.bat or Windows Bash.' >&2; exit 1 ;;
    esac
    if [[ $(uname -m) != x86_64 ]]; then
        echo 'The Windows portable build requires x86-64 MSYS2 UCRT64.' >&2
        exit 1
    fi
    # make dist refuses these too, but only after the long dependency builds.
    if [[ -f extracted/romfs/Pack/Bootup.pack || -f runtime/game_place_table.inc ]]; then
        echo 'Use a source-only checkout for packaging. This checkout has game data used by the place table build.' >&2
        exit 1
    fi

    if ! windows_tools_ready || ! command -v nasm >/dev/null; then
        if [[ ${SAVAGEWIND_WINDOWS_SETUP_DONE:-} == 1 ]]; then
            echo 'Windows build prerequisites are still unavailable after setup. See docs/BUILD-windows.md.' >&2
            exit 1
        fi
        command -v powershell.exe >/dev/null || { echo 'Windows PowerShell is required for setup.' >&2; exit 1; }
        powershell.exe -NoProfile -ExecutionPolicy Bypass -File "$(cygpath -w tools/setup_windows.ps1)"
        export SAVAGEWIND_WINDOWS_SETUP_DONE=1
        export MSYSTEM=UCRT64 CHERE_INVOKING=1
        exec /c/msys64/usr/bin/bash.exe -l ./build.sh windows-portable
    fi

    local rtc_prefix pgo shim_dir keep_dir entry zip
    export JOBS=${JOBS:-8}
    export MP_RTC_PREFIX=build/multiplayer-deps
    rtc_prefix="$PWD/$MP_RTC_PREFIX"
    CC=clang CXX=clang++ sh tools/build_multiplayer_deps.sh "$rtc_prefix"
    export PATH="$rtc_prefix/bin:$PATH"

    # LGPL FFmpeg, the frozen generator and the compiler the start screen builds the game library with.
    make deps-windows
    PYINSTALLER_CONFIG_DIR="$PWD/build/pyinstaller-cache" make gen-helper
    ZIG_TARGET=x86_64-windows bash tools/fetch_zig.sh
    if [[ ! -f build/fsr-dlls/amd_fidelityfx_loader_vk.dll ]]; then
        tools/venv/Scripts/python.exe tools/fetch_fsr_dlls.py ||
            echo 'AMD FSR 4 DLLs could not be downloaded; the ZIP will not include them.' >&2
    fi

    # The bundled runtime profile only fits the Clang that wrote it (tools/pgo/README.md).
    pgo=use
    if ! printf 'int main(void) { return 0; }\n' |
            clang -O2 -fprofile-instr-use=tools/pgo/runtime.profdata -x c -c - -o /dev/null >/dev/null 2>&1; then
        echo 'The installed Clang cannot read tools/pgo/runtime.profdata; building with ThinLTO only.' >&2
        pgo=
    fi

    # make dist writes the update manifest with python3, which MSYS2 UCRT64 setup does not install.
    if ! python3 -c '' >/dev/null 2>&1; then
        shim_dir="$PWD/build/portable-bin"
        mkdir -p "$shim_dir"
        printf '#!/bin/sh\nexec %q "$@"\n' "$PWD/tools/venv/Scripts/python.exe" > "$shim_dir/python3"
        chmod +x "$shim_dir/python3"
        export PATH="$shim_dir:$PATH"
    fi

    # make dist recreates build/dist/. Keep anything else there, such as an AppImage.
    keep_dir=
    if [[ -d build/dist ]]; then
        keep_dir=$(mktemp -d build/dist-keep.XXXXXX)
        for entry in build/dist/* build/dist/.[!.]*; do
            [[ -e $entry && ${entry##*/} != 'Savage Wind' ]] || continue
            mv -- "$entry" "$keep_dir/"
        done
        trap "$(printf 'mkdir -p build/dist; for e in %q/* %q/.[!.]*; do [ -e "$e" ] && mv -n -- "$e" build/dist/; done; rmdir -- %q' \
            "$keep_dir" "$keep_dir" "$keep_dir")" EXIT
    fi

    make dist DIST_PGO="$pgo" DIST_LTO=thin MP_RTC_PREFIX="$MP_RTC_PREFIX"

    zip="build/dist/SavageWind-$(make -s print-version)-windows.zip"
    [[ -f $zip ]] || { echo "Expected $zip after make dist." >&2; exit 1; }
    printf 'Windows portable ZIP: %s\n' "$zip"
    printf 'Extract it to a writable folder and run savagewind.exe.\n'
}

if (( $# == 0 )); then
    printf 'Choose a build platform:\n  1  Linux (AppImage)\n  2  Windows\n  3  Windows Portable (ZIP)\n'
    printf 'Platform [1/2/3]: '
    IFS= read -r platform || exit 1
    case $platform in
        1) set -- linux ;;
        2) set -- windows ;;
        3) set -- windows-portable ;;
        *) usage >&2; exit 2 ;;
    esac
fi

platform=$1
shift
case ${platform,,} in
    linux) build_linux "$@" ;;
    windows) build_windows "$@" ;;
    windows-portable) build_windows_portable "$@" ;;
    --help|-h) usage ;;
    *) usage >&2; exit 2 ;;
esac
