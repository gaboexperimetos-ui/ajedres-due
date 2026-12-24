# Atajos de la raiz de Proyectos.

APP     ?= plantilla
DUE_DIR := firmware/ports/due
KBD_LAYOUT ?= la
KBD_DEBUG ?= 0
KBD_DISABLE ?= 0
DETECT  := scripts/detect-mcu.sh

.PHONY: help detect test due due-upload monitor tree clean chess chess-upload chess-native chess-upload-native check mock fat size web desktop chess-book
# Variables de compilacion de la Due:
#   EXTRA        defines extra, ej. EXTRA=-DMSC_SEND_TIMEOUT_MS=500
#   KBD_LAYOUT   teclado del PC destino: la (defecto) | es | us
#   KBD_DEBUG=1  trazas por el puerto serie
#   KBD_DISABLE=1 quita del firmware el tecleado automatico (Win+R / Ctrl+Alt+T)

help:
	@echo "make detect      - Detecta el microcontrolador conectado"
	@echo "make test        - Compila y ejecuta $(APP) en el PC"
	@echo "make due         - Compila el blink para la Arduino Due"
	@echo "make due-upload  - Sube el blink a la Due en /dev/ttyACM0"
	@echo "make chess       - Compila el motor (FQBN Programming: arduino_due_x_dbg)"
	@echo "make chess-upload- Sube el motor por el puerto de programacion"
	@echo "make chess-native- Compila el motor para el USB nativo (arduino_due_x)"
	@echo "make chess-upload-native- Sube el motor por el USB nativo: el que necesita este firmware"
	@echo "make mock          - Tipa el firmware en el PC con cabeceras simuladas (sin placa)"
	@echo "make chess-book  - Reentrena el libro de aperturas por autojuego"
	@echo "make check       - Pruebas del firmware en el PC (motor, MSC, teclado, Windows, FAT12)"
	@echo "make fat         - Regenera la imagen FAT12 de la unidad MSC (chess/msc_image.h)"
	@echo "make size          - Cuanta flash y SRAM usa el firmware compilado"
	@echo "make web         - Sirve el tablero web en http://localhost:8000"
	@echo "make desktop     - Instala la app, el acceso directo y la auto-apertura USB"
	@echo "make monitor     - Abre el monitor serie a 115200"
	@echo "make tree        - Muestra el arbol de carpetas"
	@echo "make clean       - Borra los artefactos de compilacion"
	@echo ""
	@echo "Variables: APP=$(APP) KBD_LAYOUT=$(KBD_LAYOUT) KBD_DEBUG=$(KBD_DEBUG) KBD_DISABLE=$(KBD_DISABLE)"

detect:
	@./$(DETECT)

test:
	@$(MAKE) -C firmware/apps/$(APP) test

due:
	@$(MAKE) -C $(DUE_DIR) test

due-upload:
	@$(MAKE) -C $(DUE_DIR) upload

chess:
	@$(MAKE) -C $(DUE_DIR) compile SKETCH=chess EXTRA="$(EXTRA)" KBD_LAYOUT="$(KBD_LAYOUT)" KBD_DEBUG="$(KBD_DEBUG)" KBD_DISABLE="$(KBD_DISABLE)"

chess-upload:
	@$(MAKE) -C $(DUE_DIR) upload SKETCH=chess EXTRA="$(EXTRA)" KBD_LAYOUT="$(KBD_LAYOUT)" KBD_DEBUG="$(KBD_DEBUG)" KBD_DISABLE="$(KBD_DISABLE)"

chess-native:
	@$(MAKE) -C $(DUE_DIR) compile SKETCH=chess FQBN=arduino:sam:arduino_due_x EXTRA="$(EXTRA)" KBD_LAYOUT="$(KBD_LAYOUT)" KBD_DEBUG="$(KBD_DEBUG)" KBD_DISABLE="$(KBD_DISABLE)"

chess-upload-native:
	@$(MAKE) -C $(DUE_DIR) upload SKETCH=chess FQBN=arduino:sam:arduino_due_x EXTRA="$(EXTRA)" KBD_LAYOUT="$(KBD_LAYOUT)" KBD_DEBUG="$(KBD_DEBUG)" KBD_DISABLE="$(KBD_DISABLE)"

chess-book:
	@$(MAKE) -C $(DUE_DIR) book

check:
	@$(MAKE) -C $(DUE_DIR) check

mock:
	@$(MAKE) -C $(DUE_DIR) mock

size:
	@./scripts/firmware-size.sh

fat:
	@$(MAKE) -C $(DUE_DIR) fat

web:
	@echo "Abre http://localhost:8000 en Chrome o Edge (Ctrl+C para parar)."
	@python3 -m http.server 8000 --directory $(DUE_DIR)/web

desktop:
	@./scripts/install-desktop.sh

monitor:
	@$(MAKE) -C $(DUE_DIR) monitor

tree:
	@find . -type d -not -path './.git*' -not -path './firmware/build*' | sort

clean:
	@rm -rf firmware/build
	@echo "Limpio."
