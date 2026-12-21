# Rescate LAN Linux desde la terminal

Para una máquina Linux que puede quedarse sin red, el ESP32-S3 se conecta por WiFi y
ofrece una consola serie por USB durante una ventana manual de 15 minutos. Linux debe
seguir funcionando y alguien con acceso local debe poder armar la consola. No recupera
una máquina apagada, un BIOS detenido ni una caída de la red que también usa el ESP.

Si querés conservar el historial, ejecutá `tools/femtokvm init` antes del primer
`install`. Para volver a usar una placa, consultar el equipo sin conexión o recuperar
el proyecto, seguí [Operar el lab](OPERACION.md).

## Nivel 1 · Preparar los equipos mientras tienen red

Desde la Mac u otra máquina del operador con Python 3.10+ y SSH, usá los alias de
tu inventario. Estos nombres son ejemplos. No hace falta crear un proyecto,
configurar WiFi, conectar la placa ni instalar PlatformIO para este paso.

```sh
tools/femtokvm install debian1 root@pve1 alpine1 omarchy1 --dry-run
tools/femtokvm install debian1 root@pve1 alpine1 omarchy1
```

Para automatizar usá `tools/femtokvm --non-interactive install HOST...` con claves
SSH y permisos no interactivos. El comando intenta cada destino una vez, informa
los que fallaron y devuelve error si alguno quedó sin preparar. En destino usa
`sh`, `tar`, `gzip`, `mktemp` y privilegios de root, directamente o vía `sudo` o
`doas`. Repetir la instalación actualiza dos archivos en `/usr/local`. No arranca
servicios ni abre la consola.

| Destino | Cómo se abre la consola al armar | Qué comprobar antes de depender del rescate |
| --- | --- | --- |
| Debian y host Proxmox VE | systemd y `agetty` | La placa debe quedar en el host si se quiere rescatar el hipervisor. |
| Omarchy sobre Arch | systemd y `agetty` | Probar una cuenta que permita iniciar sesión por consola serie. |
| Alpine | `getty` de BusyBox, sin cambiar `inittab` | Verificar que `/usr/local` persista tras reiniciar y que exista una cuenta autorizada para la consola. |

En una VM pasá el dispositivo USB completo al invitado para que vea la consola y
el disco. La instalación no modifica usuarios, claves ni permisos de login.
Para llevar el kit sin SSH ejecutá `tools/femtokvm package`, copiá sólo
`dist/femtokvm-rescue.tar.gz` y, en una carpeta vacía del Linux como root, ejecutá

```sh
tar -xzf femtokvm-rescue.tar.gz
sh femtokvm-install-rescue --check
sh femtokvm-install-rescue
```

Sin placa, `/usr/local/sbin/femtokvm-console-arm check` comprueba las herramientas.
**Cuando se caiga la red**, conectá una S3 de rescate configurada y ejecutá
`/usr/local/sbin/femtokvm-console-arm arm` como root. Confirmá el aviso en una LAN
controlada. Al terminar usá `/usr/local/sbin/femtokvm-console-arm disarm`.

## Nivel 2 · Equipo sin red y sin paquete

Una **S3 Zero nueva con la solución rescue** lleva el kit en el disco USB
`FEMTO` de solo lectura. El firmware debe haberse preparado y grabado antes.
En una consola local de root, con `/mnt` libre y una sola placa, ejecutá

```sh
mount -r LABEL=FEMTO /mnt && sh /mnt/rescate
```

Si el escritorio ya montó la unidad, usá su ruta directamente. Si el sistema
no resuelve etiquetas, identificá la unidad con `blkid` y montá su ruta con
`mount -r -t vfat`. Se necesitan los controladores de almacenamiento USB, FAT y
CDC ACM. Con el disco montado, `sh /mnt/rescate disarm` cierra la consola.
Para dejar el equipo preparado para el próximo incidente ejecutá
`sh /mnt/install`. Terminá con `umount /mnt` si lo montaste ahí.

El modo temporal usa `/run` y no instala los ejecutables. El disco contiene
solamente los scripts. La placa espera el comando y la confirmación local.
Conservá una cuenta Linux con contraseña usable por consola para el login remoto.
La sección [Conexión](#conexión) explica el paso desde la máquina del operador.

Las altas nuevas con `--solution rescue` en Zero incluyen el disco salvo que
indiques `--no-usb-kit`. Un clon hereda la selección de origen. Para una Zero
de rescate existente se puede poner `"rescue_disk": true` en `instance.json` y
volver a compilar y grabar. En DevKitC usá el paquete o un pendrive aparte.
El comando `tools/femtokvm check ID` muestra si la configuración incluye el kit.

### Alcance probado

`tools/test-linux-rescue.sh` usa Docker y Go en la máquina de desarrollo. En
Alpine 3.21, Debian 13 y Arch base prueba ambos caminos sin red hasta el
prompt de login y el desarme. Usa una pseudoterminal, un ACK simulado y los
getty de las distribuciones. En Debian y Arch se simula systemctl. Queda por
probar en hardware la enumeración USB compuesta, el login autenticado y el
cierre por DTR en cada destino, incluidos Proxmox VE y Omarchy.

## Preparar la placa de rescate

En la máquina del operador, desde la raíz de la plataforma, con Python 3.10+ y PlatformIO
(`pio` en PATH, en `~/.platformio/penv/bin` o indicado por `PIO`), ejecutá

```sh
tools/femtokvm new
```

Elegí **Linux LAN rescue**, un nombre como `nodo1`, la placa, y una red. La contraseña
se ingresa sin eco. Dejá syslog vacío si no tenés un receptor. El alias SSH del Linux es
opcional. Aceptá compilar si querés preparar las imágenes ahora. Ningún paso de `new`
escribe en USB, conecta por SSH o abre la consola.

Los comandos usan `~/.femtokvm` por defecto. Para cambiarlo, exportá
`FEMTOK_PROJECT=/ruta/al/proyecto` o poné `--project RUTA` antes del subcomando.
Un proyecto nuevo recibe su propio manifiesto. Las instancias administradas usan
`instances/ID/device.json` y una red en `private/networks/`. Al materializar, nunca
leen el archivo global de la plataforma. Las instancias clásicas conservan su flujo.

```sh
tools/femtokvm list
tools/femtokvm check nodo1
tools/femtokvm deploy nodo1 --dry-run
tools/femtokvm deploy nodo1
```

El último comando genera el juego de imágenes en `private/builds/nodo1/`. Omitilo si
ya compilaste con el asistente. LittleFS contiene datos privados. Para copiar por
pendrive llevá únicamente la carpeta **linux/** con los tres scripts.

### USB en la máquina del operador

Respaldá `/runs.log` y conservá la configuración si la placa ya está en uso. Esta
operación reemplaza LittleFS. Con una Zero anterior al cambio de particiones hace
falta este flash completo antes de cualquier OTA nueva. Ver [RUNBOOK](RUNBOOK.md).
Usá el puerto real de tu placa, de preferencia desconectando las demás.

```sh
tools/femtokvm deploy nodo1 --flash --port /dev/ttyACM0
```

En Zero mantené BOOT, tocá RESET y soltá BOOT cuando te lo indique. En automatización
entrá en modo descarga antes de ejecutar. Tras escribir desconectá y reconectá la placa.
En DevKitC conectá UART para grabar y USB nativo al Linux para usar la consola.
Ver [cableado](WIRING.md).

### Linux con acceso SSH

Si ya usaste el nivel 1 podés omitir los dos comandos de instalación.
Si no guardaste el alias SSH agregá `--host usuario@equipo` en cada comando.

```sh
tools/femtokvm rescue nodo1 install --dry-run
tools/femtokvm rescue nodo1 install
tools/femtokvm rescue nodo1 verify
tools/femtokvm rescue nodo1 arm
tools/femtokvm rescue nodo1 disarm
```

Ejecutá `disarm` al terminar la prueba. `verify` compara el ID USB con el último
build preparado, exige una sola placa reconocida y consulta el estado del CDC.
Un getty inactivo antes de armar es normal. Dos placas del mismo build comparten
ID. El proyecto guarda la serie observada y rechaza un préstamo incompatible.
Verificá también el login y el destino antes de intervenir.

### Conexión

En otro equipo de la LAN controlada usá el comando de conexión que imprime ARM.
Ingresá el código de sesión, comprobá que coincida y confirmá con Enter. Comprobá el
login y el nombre de máquina con `hostname`. Salí y desarmá en el Linux con el mismo
método que usaste para armar. El [runbook](RUNBOOK.md) describe el protocolo y el diagnóstico. Para repetir una ventana abandonada, desarmá primero.
El ARM habilita también la aplicación de actualizaciones OTA si están configuradas.

## Segundo equipo y automatización

Con la red anterior guardada, cambiá sólo el identificador y el alias SSH.

```sh
tools/femtokvm --non-interactive new nodo2 --from nodo1 --host linux2
tools/femtokvm deploy nodo2 --dry-run
tools/femtokvm deploy nodo2
```

Para empezar desde cero en un script, entregá la contraseña en la variable de entorno
`FEMTOK_WIFI_PASS` sólo durante el primer comando. La red se registra una vez.

```sh
tools/femtokvm --non-interactive network lab --ssid MiRed
unset FEMTOK_WIFI_PASS
tools/femtokvm --non-interactive new nodo3 --solution rescue --network lab --host linux3
tools/femtokvm --non-interactive rescue nodo3 install --dry-run
```

Sin terminal se activa el modo automático. SSH usa BatchMode y, si hace falta, sudo -n o doas -n. Si no hay
permisos preconfigurados, usá la instalación interactiva o el pendrive. Para armar
en automatización se necesita `arm --yes` en una LAN controlada. El código de sesión
sale por la terminal, evitá guardarlo en logs.

También hay `--solution wol --network lab --mac 02:00:00:00:00:01`,
`observe --network lab --syslog RECEPTOR`, `blank`, `vostro` e `hid-wake`.
Para las últimas dos recetas el envío de teclas requiere `--enable-keys` al crear.
El clon reinicia el envío de teclas, syslog, alias SSH y OTA. WoL requiere otra MAC.
Un equipo desconocido necesita [calibración de perfil](PROFILE_AUTHORING.md).

## Catálogo privado y reutilización

Desde un checkout limpio y con la variante en modo release, ejecutá `env -u FEMTOK_PROJECT make verify-builds`
y después

```sh
tools/femtokvm release nodo1
tools/femtokvm images
```

El comando imprime el directorio de la variante. Conservá su ruta en `IMAGEN` y usá

```sh
tools/femtokvm deploy nodo2 --image "$IMAGEN" --dry-run
tools/femtokvm deploy nodo2 --image "$IMAGEN"
```

El directorio de release sólo admite cuatro binarios de plataforma y `release.json`.
La comprobación compara versión, placa, selección, recetas y hashes. La reutilización
evita recompilar la app y genera el LittleFS local con PlatformIO. Para grabar esos
mismos bytes agregá `--image "$IMAGEN"` también al comando de flash. Una release local
es candidata hasta completar las pruebas de banco. No se publica automáticamente.

Para preparar una actualización OTA local seguí el [runbook de OTA](RUNBOOK.md#private-ota-preparation-for-managed-linux-rescue-nodes).

La [guía del catálogo](../catalog/README.md) explica cómo generar y conservar
las imágenes. El catálogo público empieza vacío. Para compilar una release usá
un clon Git limpio. La descarga de fuentes sin historial sirve para leer el código
y generar el kit Linux.
