#!/bin/sh
# CuerdOS LXQt Widgets: ./install.sh [install|uninstall]
set -eu
cd "$(dirname "$0")"

case "${LC_ALL:-${LC_MESSAGES:-${LANG:-}}}" in
es*) T_ROOT="Ejecuta el script como usuario normal; pedirá permisos al instalar."; T_USAGE="Uso" ;;
pt*) T_ROOT="Execute o script como usuário normal; ele pedirá permissão ao instalar."; T_USAGE="Uso" ;;
ca*) T_ROOT="Executeu l'script com a usuari normal; demanarà permisos en instal·lar."; T_USAGE="Ús" ;;
ja*) T_ROOT="スクリプトは一般ユーザーで実行してください。インストール時に権限を要求します。"; T_USAGE="使い方" ;;
ko*) T_ROOT="일반 사용자로 스크립트를 실행하세요. 설치할 때 권한을 요청합니다."; T_USAGE="사용법" ;;
*) T_ROOT="Run this script as a regular user; it will ask for permission when installing."; T_USAGE="Usage" ;;
esac

if [ "$(id -u)" -eq 0 ]; then
    echo "$T_ROOT" >&2
    exit 1
fi

case ${1:-install} in
    install)   docky=install;   other=install ;;
    uninstall) docky=uninstall; other=clean ;;
    *) echo "$T_USAGE: $0 [install|uninstall]" >&2; exit 1 ;;
esac

echo "== docky"
sh docky/docky.sh "$docky"
for plugin in lxqt-mixer lxqt-player; do
    echo "== $plugin"
    sh "$plugin/install.sh" "$other"
done
