# CuerdOS LXQt Widgets

- **docky**: barra de tareas de iconos con anclados y vista previa de ventanas.
- **lxqt-mixer**: mezclador de volumen.
- **lxqt-player**: control de reproductores (MPRIS).

## Requisitos

LXQt 2.x con Qt 6. Docky funciona en Xorg y en Wayland con labwc, sway, wayfire, Hyprland o niri (no en KWin).

### Para compilar (Void Linux)

    sudo xbps-install -S cmake gcc pkg-config \
        qt6-base-devel qt6-wayland-devel qt6-tools-devel \
        kf6-kwindowsystem-devel libqtxdg-devel liblxqt-devel lxqt-panel \
        wayland-devel wayland-protocols libxcb-devel

En otras distribuciones, instala los paquetes equivalentes. `wayland-protocols` debe ser 1.37 o posterior.

### Para usarlos

- Mezclador y volumen del reproductor: `pactl` (PulseAudio o PipeWire-Pulse). Sin él se usa `amixer` (`alsa-utils`).
- Reproductor: una aplicación compatible con MPRIS.
- Notificaciones de volumen: un servicio de notificaciones, como `lxqt-notificationd`.
- Miniaturas de Docky en Wayland: wlroots 0.20 (labwc 0.20 o Sway 1.12).

## Instalar

    ./install.sh

Idiomas: inglés, español, portugués, catalán, japonés y coreano.

Si no se detectan las cabeceras de lxqt-panel, el plugin se omite y se conserva la versión instalada.

Compila los tres, los instala en `/usr` y reinicia el panel si estaba abierto. Después añádelos desde "Gestionar widgets".
Si tenías `docklike`, se sustituye por Docky.

## Desinstalar

    ./install.sh uninstall

## Pendiente de confirmar

- Que Docky marque como activas todas las aplicaciones (se vio con qterminal y mpc-qt).
- Que cerrar una ventana desde Docky funcione con qterminal.
