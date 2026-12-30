#!/bin/sh
set -eu

cd "$(dirname "$0")"

prefix=${PREFIX:-/usr}
conf=${XDG_CONFIG_HOME:-$HOME/.config}/lxqt/panel.conf

case "${LC_ALL:-${LC_MESSAGES:-${LANG:-}}}" in
es*) T_ROOT="Ejecuta el script como usuario normal; pedirá permisos al instalar."; T_USAGE="Uso"; T_OPTS="opciones de cmake"; T_SKIP="No se detectó lxqt-panel: se omite" ;;
pt*) T_ROOT="Execute o script como usuário normal; ele pedirá permissão ao instalar."; T_USAGE="Uso"; T_OPTS="opções do cmake"; T_SKIP="lxqt-panel não detectado: ignorando" ;;
ca*) T_ROOT="Executeu l'script com a usuari normal; demanarà permisos en instal·lar."; T_USAGE="Ús"; T_OPTS="opcions de cmake"; T_SKIP="No s'ha detectat lxqt-panel: s'omet" ;;
ja*) T_ROOT="スクリプトは一般ユーザーで実行してください。インストール時に権限を要求します。"; T_USAGE="使い方"; T_OPTS="cmake のオプション"; T_SKIP="lxqt-panel が見つからないためスキップします:" ;;
ko*) T_ROOT="일반 사용자로 스크립트를 실행하세요. 설치할 때 권한을 요청합니다."; T_USAGE="사용법"; T_OPTS="cmake 옵션"; T_SKIP="lxqt-panel을 찾을 수 없어 건너뜁니다:" ;;
*) T_ROOT="Run this script as a regular user; it will ask for permission when installing."; T_USAGE="Usage"; T_OPTS="cmake options"; T_SKIP="lxqt-panel not detected: skipping" ;;
esac

if [ "$(id -u)" -eq 0 ]; then
    echo "$T_ROOT" >&2
    exit 1
fi

if command -v sudo >/dev/null; then root=sudo; else root=doas; fi

remove() {
    for dir in /usr /usr/local "$prefix"; do
        for name in "$@"; do
            for file in "$dir/lib/lxqt-panel/lib$name.so" \
                        "$dir/lib64/lxqt-panel/lib$name.so" \
                        "$dir/share/lxqt/lxqt-panel/$name.desktop"; do
                if [ -e "$file" ]; then
                    $root rm -v "$file"
                fi
            done
        done
    done
}

build() {
    rm -rf build
    cmake -B build -DCMAKE_INSTALL_PREFIX="$prefix" -DCMAKE_INSTALL_LIBDIR=lib "$@"
    cmake --build build -j"$(nproc)"
}

restart_panel() {
    running=false
    if pkill -x lxqt-panel; then
        running=true
        sleep 1
    fi
    if [ -f "$conf" ] && grep -q '^type=docklike$' "$conf"; then
        cp "$conf" "$conf.bak"
        sed -i "s/^type=docklike$/type=$1/" "$conf"
    fi
    if $running && ! pgrep -x lxqt-panel >/dev/null; then
        setsid -f lxqt-panel >/dev/null 2>&1
    fi
}

action=${1:-help}
[ $# -gt 0 ] && shift

case $action in
    install)
        build "$@"
        if [ ! -e build/libdocky.so ]; then
            echo "$T_SKIP docky"
            exit 0
        fi
        remove docklike docky
        $root cmake --install build
        restart_panel docky
        ;;
    clean)
        remove docklike
        rm -rf build
        ;;
    uninstall)
        remove docklike docky
        ;;
    *)
        echo "$T_USAGE: $0 install|clean|uninstall [$T_OPTS]"
        ;;
esac
