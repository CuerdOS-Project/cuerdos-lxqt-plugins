#!/bin/sh
# lxqt-player: clean previous versions and install the new one (en/es/pt/ca/ja/ko)
set -e
cd "$(dirname "$(readlink -f "$0")")"

case "${LC_ALL:-${LC_MESSAGES:-$LANG}}" in
es*) T_BUILD="Compilando..."; T_CLEAN="Eliminando versiones anteriores..."; T_INSTALL="Instalando..."
     T_DONE="Listo."; T_PANEL="Reiniciando el panel..."; T_DEL="Eliminado:"; T_USAGE="Uso"
     T_SKIP="No se detectó lxqt-panel: se omite" ;;
pt*) T_BUILD="Compilando..."; T_CLEAN="Removendo versões anteriores..."; T_INSTALL="Instalando..."
     T_DONE="Pronto."; T_PANEL="Reiniciando o painel..."; T_DEL="Removido:"; T_USAGE="Uso"
     T_SKIP="lxqt-panel não detectado: ignorando" ;;
ca*) T_BUILD="S'està compilant..."; T_CLEAN="S'eliminen les versions anteriors..."; T_INSTALL="S'està instal·lant..."
     T_DONE="Fet."; T_PANEL="Es reinicia el quadre..."; T_DEL="Eliminat:"; T_USAGE="Ús"
     T_SKIP="No s'ha detectat lxqt-panel: s'omet" ;;
ja*) T_BUILD="ビルド中..."; T_CLEAN="以前のバージョンを削除中..."; T_INSTALL="インストール中..."
     T_DONE="完了しました。"; T_PANEL="パネルを再起動中..."; T_DEL="削除しました:"; T_USAGE="使い方"
     T_SKIP="lxqt-panel が見つからないためスキップします:" ;;
ko*) T_BUILD="빌드 중..."; T_CLEAN="이전 버전 제거 중..."; T_INSTALL="설치 중..."
     T_DONE="완료."; T_PANEL="패널 다시 시작 중..."; T_DEL="제거됨:"; T_USAGE="사용법"
     T_SKIP="lxqt-panel을 찾을 수 없어 건너뜁니다:" ;;
*)   T_BUILD="Building..."; T_CLEAN="Removing previous versions..."; T_INSTALL="Installing..."
     T_DONE="Done."; T_PANEL="Restarting the panel..."; T_DEL="Removed:"; T_USAGE="Usage"
     T_SKIP="lxqt-panel not detected: skipping" ;;
esac

SUDO=""
[ "$(id -u)" -eq 0 ] || SUDO="sudo"

build() {
    echo "$T_BUILD"
    rm -rf build
    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
    cmake --build build -j"$(nproc)"
}

clean() {
    echo "$T_CLEAN"
    for f in /usr/lib*/lxqt-panel/liblxqt-player.so /usr/lib/*/lxqt-panel/liblxqt-player.so \
             /usr/local/lib*/lxqt-panel/liblxqt-player.so /usr/local/lib/*/lxqt-panel/liblxqt-player.so \
             /usr/share/lxqt/lxqt-panel/lxqt-player.desktop /usr/local/share/lxqt/lxqt-panel/lxqt-player.desktop; do
        if [ -e "$f" ]; then
            $SUDO rm -f "$f"
            echo "$T_DEL $f"
        fi
    done
}

install_new() {
    echo "$T_INSTALL"
    $SUDO cmake --install build
}

restart_panel() {
    pgrep -x lxqt-panel >/dev/null || return 0
    echo "$T_PANEL"
    pkill -x lxqt-panel || true
    sleep 2
    # the LXQt session may have restarted it already
    pgrep -x lxqt-panel >/dev/null || setsid lxqt-panel >/dev/null 2>&1 &
}

case "${1:-install}" in
    install) build  # build first: keeps the old one if it fails
             if [ ! -e build/liblxqt-player.so ]; then echo "$T_SKIP lxqt-player"; exit 0; fi
             clean; install_new; restart_panel ;;
    clean)   clean; rm -rf build; restart_panel ;;
    build)   build ;;
    *)       echo "$T_USAGE: $0 [install|clean|build]"; exit 1 ;;
esac
echo "$T_DONE"
