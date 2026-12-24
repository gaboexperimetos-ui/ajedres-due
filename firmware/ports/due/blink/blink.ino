// Ejemplo para Arduino Due sin hardware adicional:
// solo el cable USB, el LED integrado (pin 13) y el monitor serie.

const uint8_t LED = LED_BUILTIN;                 // pin 13 en la Due
const uint16_t PERIODOS[] = {1000, 500, 250, 100};
const uint8_t ULTIMO = sizeof(PERIODOS) / sizeof(PERIODOS[0]) - 1;

uint8_t nivel = 0;                               // indice en PERIODOS
bool encendido = false;
uint32_t ultimoCambio = 0;
uint32_t ultimoLatido = 0;
uint32_t flancos = 0;

// Usa el USB nativo si esta conectado; si no, la UART del puerto Programming.
Stream &consola() {
  return SerialUSB ? (Stream &)SerialUSB : (Stream &)Serial;
}

void ayuda() {
  consola().println(F("Comandos: + mas rapido | - mas lento | 0 apagar | ? ayuda"));
}

void setup() {
  pinMode(LED, OUTPUT);
  Serial.begin(115200);                          // UART0 -> puerto Programming
  SerialUSB.begin(115200);                       // USB nativo, si esta conectado
  delay(300);                                    // deja enumerar el USB
  consola().println();
  consola().println(F("Due lista: LED integrado en el pin 13, sin hardware extra."));
  ayuda();
}

void loop() {
  uint32_t ahora = millis();

  if (ahora - ultimoCambio >= PERIODOS[nivel]) {
    ultimoCambio = ahora;
    encendido = !encendido;
    digitalWrite(LED, encendido);
    flancos++;
  }

  if (ahora - ultimoLatido >= 1000) {
    ultimoLatido = ahora;
    consola().print(F("t="));
    consola().print(ahora / 1000);
    consola().print(F("s  led="));
    consola().print(encendido ? F("ON") : F("OFF"));
    consola().print(F("  periodo="));
    consola().print(PERIODOS[nivel]);
    consola().print(F("ms  flancos="));
    consola().println(flancos);
  }

  if (consola().available()) {
    char c = consola().read();
    bool cambio = true;
    switch (c) {
      case '+': if (nivel < ULTIMO) nivel++; break;
      case '-': if (nivel > 0) nivel--; break;
      case '0': nivel = 0; encendido = false; digitalWrite(LED, LOW); break;
      case '?': ayuda(); break;
      default: cambio = false; break;
    }
    if (cambio) {
      consola().print(F("periodo: "));
      consola().print(PERIODOS[nivel]);
      consola().println(F(" ms"));
    }
  }
}
