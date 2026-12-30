# lxqt-docky

Plugin para lxqt-panel (LXQt 2.x, Qt 6): iconos agrupados por aplicación.

- Xorg: KWindowSystem.
- Wayland: `wlr-foreign-toplevel-management` (labwc, sway, wayfire, Hyprland, niri). No funciona en KWin.

Requisitos: ver `../README.md`. Miniaturas: Xorg mediante XComposite; Wayland necesita wlroots 0.20 (labwc 0.20 o Sway 1.12).

## Instalar

    ./docky.sh install      compila, quita la versión anterior e instala Docky
    ./docky.sh clean        quita solo la versión anterior (docklike) y la carpeta build
    ./docky.sh uninstall    quita docklike y Docky

Sin cabeceras de lxqt-panel:

    ./docky.sh install -DLXQT_PANEL_SOURCE=/ruta/a/lxqt-panel

Si el widget anterior estaba en el panel, se sustituye por Docky y se guarda `panel.conf.bak`.
Si no, añádelo desde "Gestionar widgets".

## Uso

- Clic: abrir, activar, minimizar o listar ventanas.
- Clic central: nueva instancia.
- Rueda: alternar ventanas.
- Clic derecho: acciones, anclar y cerrar.
- Arrastrar: reordenar, o anclar un icono abierto soltándolo sobre los anclados.
- Arrastrar un `.desktop` (gestor de archivos o menú) al panel: anclarlo.
- Botón `+`: buscar y añadir varias aplicaciones.
- Clic derecho → Settings: tamaño, separación, indicador y lista de anclados.
- Pestaña Títulos: título de ventana, agrupación, ancho máximo y posición en panel vertical.
- Panel vertical: los iconos quedan centrados. En modo automático el título va debajo del icono si el panel es estrecho.
- Pestaña Dock: zoom, fondo, papelera y descargas. Vaciar la papelera solo afecta a la del usuario, no a otros discos.
