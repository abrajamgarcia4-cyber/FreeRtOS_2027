#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/timers.h>

// Definición de pines
#define BTN_PILOTO      11
#define BTN_MOTOR       10
#define BTN_CINTURON    9
#define POT_TEMP        1
#define LED_ALARMA      7

#define I2C_SDA 13
#define I2C_SCL 12

// Dirección I2C típica para LCD 16x2 es 0x27 o 0x3F
LiquidCrystal_I2C lcd(0x22, 16, 2);

// Handles para Tareas y Timer
TaskHandle_t TareaSensoresHandle = NULL;
TaskHandle_t TareaDisplayHandle = NULL;
TimerHandle_t TimerAlarma = NULL;

// Variables globales compartidas
volatile bool pilotoSentado = false;
volatile bool motorEncendido = false;
volatile bool cinturonPuesto = false;
volatile int tempMotor = 0;
volatile bool estadoAlarma = false;

// Callback del Timer de FreeRTOS para parpadear el LED
void callbackTimerAlarma(TimerHandle_t xTimer) {
  static bool ledState = false;
  if (estadoAlarma) {
    ledState = !ledState;
    digitalWrite(LED_ALARMA, ledState);
  }
}

// Tarea 1: Leer entradas (Botones y Potenciómetro) y evaluar lógica de alarma
void TareaSensores(void *pvParameters) {
  for (;;) {
    // Leer botones (Lógica invertida porque usan INPUT_PULLUP)
    pilotoSentado = !digitalRead(BTN_PILOTO);
    motorEncendido = !digitalRead(BTN_MOTOR);
    cinturonPuesto = !digitalRead(BTN_CINTURON);

    // Leer potenciómetro y mapear a temperatura (0 a 120 grados)
    int lecturaPot = analogRead(POT_TEMP);
    tempMotor = map(lecturaPot, 0, 4095, 0, 120);

    // Lógica de alarma: Motor encendido + Piloto sentado + Sin cinturón
    bool requiereAlarma = (motorEncendido && pilotoSentado && !cinturonPuesto);

    if (requiereAlarma && !estadoAlarma) {
      estadoAlarma = true;
      // Iniciar temporizador (parpadeo cada 250ms)
      xTimerStart(TimerAlarma, 0); 
    } 
    else if (!requiereAlarma && estadoAlarma) {
      estadoAlarma = false;
      // Detener temporizador y apagar LED
      xTimerStop(TimerAlarma, 0);
      digitalWrite(LED_ALARMA, LOW);
    }

    // Retardo de 100ms para no saturar el procesador (Anti-rebote rudimentario)
    vTaskDelay(pdMS_TO_TICKS(100));
  }
}

// Tarea 2: Actualizar la pantalla LCD I2C
void TareaDisplay(void *pvParameters) {
  for (;;) {
    lcd.setCursor(0, 0);
    lcd.print("Temp Motor: ");
    lcd.print(tempMotor);
    lcd.print(" C  "); // Espacios extra para limpiar caracteres antiguos

    lcd.setCursor(0, 1);
    if (estadoAlarma) {
      lcd.print("ABROCHE CINTURON");
    } else {
      lcd.print("SISTEMA OK      ");
    }

    // Actualizar la pantalla cada 300ms
    vTaskDelay(pdMS_TO_TICKS(300));
  }
}

void setup() {
  Serial.begin(115200);
  // En el setup(), antes de lcd.init() agrega:
  Wire.begin(I2C_SDA, I2C_SCL);
  // Configurar pines
  pinMode(BTN_PILOTO, INPUT_PULLUP);
  pinMode(BTN_MOTOR, INPUT_PULLUP);
  pinMode(BTN_CINTURON, INPUT_PULLUP);
  pinMode(LED_ALARMA, OUTPUT);

  // Inicializar LCD
  lcd.init();
  lcd.backlight();
  lcd.print("Iniciando...");
  delay(1000);
  lcd.clear();

  // Crear Timer de FreeRTOS para la alarma (250ms, auto-reload, id=0, callback)
  TimerAlarma = xTimerCreate("TimerAlarma", pdMS_TO_TICKS(250), pdTRUE, (void *)0, callbackTimerAlarma);

  // Crear Tareas
  // xTaskCreate(Funcion, Nombre, Tamaño Stack, Parametros, Prioridad, Handle)
  xTaskCreate(TareaSensores, "Sensores", 2048, NULL, 1, &TareaSensoresHandle);
  xTaskCreate(TareaDisplay, "Display", 2048, NULL, 1, &TareaDisplayHandle);
}

void loop() {
  // En FreeRTOS sobre ESP32, el loop funciona como una tarea de baja prioridad.
  // Lo dejamos vacío y dejamos que las tareas creadas hagan el trabajo.
  vTaskDelete(NULL); 
}