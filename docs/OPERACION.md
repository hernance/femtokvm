# Operar el lab con una S3 compartida

La entrada es `tools/femtokvm`, desde la raíz de un clon Git de FemtoKVM. Usá
Python 3.10+ en macOS o Linux. SSH sirve para preparar equipos con red.
PlatformIO hace falta para preparar la placa, incluso con firmware guardado.

## 1. Elegir el proyecto y consultar sin tocar equipos

```sh
export FEMTOK_PROJECT="$HOME/.femtokvm"
tools/femtokvm doctor
tools/femtokvm images
tools/femtokvm init
tools/femtokvm inventory
tools/femtokvm boards
```

El directorio del operador guarda sus instancias, imágenes y recibos. `init` se puede repetir.
Las instancias de referencia de la plataforma nunca se cuentan como equipos del lab.
`doctor` señala herramientas faltantes, configuraciones incompletas y archivos dañados.
El [catálogo](../catalog/README.md) arranca vacío. Las imágenes se crean o se importan en el proyecto del operador.
Una configuración válida sin imagen compatible necesita una compilación.

## 2. Preparar una vez por red

Ejemplo ficticio para dos equipos. Elegí alias SSH estables. La red lab pertenece a la
placa y tiene que seguir accesible durante la falla del equipo.

```sh
tools/femtokvm network lab --ssid MiRed
tools/femtokvm --non-interactive new rescate-lab --solution rescue --network lab
tools/femtokvm register equipo-a --instance rescate-lab --ssh operador@equipo-a
tools/femtokvm register equipo-b --instance rescate-lab
tools/femtokvm install equipo-a equipo-b --dry-run
tools/femtokvm install equipo-a equipo-b
tools/femtokvm status equipo-a --refresh
env -u FEMTOK_PROJECT make verify-builds
tools/femtokvm release rescate-lab
tools/femtokvm restore equipo-a --dry-run
tools/femtokvm restore equipo-a
```

La instalación guarda un resultado por destino cuando hay proyecto. Sin proyecto sigue
funcionando como instalación suelta. `--refresh` usa SSH y `sha256sum` para comparar los
dos ejecutables instalados con el checkout. La fecha de instalación, la última observación
y el último intento son hechos distintos. Un intento fallido conserva los datos previos.

`restore` busca la instancia del equipo o acepta el ID de instancia. Verifica versión,
selección y hashes. Si hay varias coincidencias, usá `--release VERSION+HASH`.
Prepara `private/builds/rescate-lab/` con LittleFS propio, sin flashear.
Para la primera grabación seguí [la guía USB](ALTA_EQUIPOS.md#preparar-la-placa-de-rescate)
y usá `deploy` con `--image` apuntando al mismo directorio de release que mostró
`restore`. Probá la consola antes de guardar la placa. Una placa ya preparada para
el sitio se puede reutilizar sin volver a grabarla.

## 3. Prestar la S3 y devolverla

Con red, leé la serie con `femtokvm-build-id` en Linux. Etiquetá físicamente la placa.
Un préstamo es un registro local. Usá `assign --dedicated` para reservar una unidad.
El ejemplo usa la serie ficticia TEST01.

```sh
tools/femtokvm assign equipo-a TEST01
tools/femtokvm rescue rescate-lab verify --host equipo-a
tools/femtokvm status equipo-a --json
```

`verify` necesita SSH y el manifiesto preparado. Verifica el build esperado, consulta
CDC y rechaza series que contradigan el préstamo. Por sí solo no demuestra el login.
Si la red ya cayó, omití esa consulta. Usá la S3 preparada y una terminal local de root.

- Con paquete instalado ejecutá `/usr/local/sbin/femtokvm-console-arm arm`.
- Sin paquete y con el disco FEMTO, seguí el [nivel 2](ALTA_EQUIPOS.md#nivel-2--equipo-sin-red-y-sin-paquete).
- Confirmá el código, el login y el nombre de máquina. Verificá la vuelta de SSH desde
  otra máquina. Cerrá la ventana con `disarm` por el mismo método y desconectá la placa.

Después de comprobar el cierre, registrá lo que realmente ocurrió. Si omitís
`--login` o `--network`, el resultado queda desconocido.

```sh
tools/femtokvm return equipo-a TEST01 --disarmed --login pass --network pass
tools/femtokvm boards --json
tools/femtokvm inventory --json
```

La devolución libera la serie y conserva la historia del equipo. `--disarmed` es
tu confirmación local. Ese comando no desarma la consola. Una placa libre puede
necesitar preparación si cambian la red o la función. Los recibos quedan en
`receipts/`, uno por hecho. Los listados y `status` son locales salvo `--refresh`.

## 4. Recuperar desde otra máquina

Con el proyecto en reposo, creá una copia en un directorio nuevo y privado.
Guardá por separado `private/networks/` y `private/keys/` en el respaldo de secretos.
Conservá también la revisión de la plataforma que figura en `snapshot.json`.

```sh
tools/femtokvm backup "$HOME/respaldo-femto-01"
```

La copia contiene el proyecto administrado estándar, recibos, releases verificadas,
el kit Linux y hashes. Incluye alias y metadatos internos. Quedan fuera LittleFS,
claves, redes, builds y archivos arbitrarios. Conservá los registros de la placa y
el estado de secuencias OTA por separado antes de cualquier actualización.

En otra máquina usá un clon Git limpio de la misma revisión y una copia de trabajo del
respaldo. Seleccionala con `FEMTOK_PROJECT`. Reponé las redes y claves o recreá la red
con `network`. Ejecutá `doctor`, `status equipo-a` y `restore equipo-a --dry-run`.
Con PlatformIO y sus dependencias disponibles, `restore equipo-a` regenera los archivos.

Para ensayar sin datos reales, `make test-restore` en un clon Git limpio compila una imagen, usa dos instancias ficticias,
aparta el original, exige reponer la red y compara el firmware, ambos LittleFS y los
scripts. No conecta hosts ni placas. La validación física se registra aparte.
