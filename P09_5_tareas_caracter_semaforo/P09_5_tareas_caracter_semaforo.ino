//#include <Arduino.h>

// Declaración del semáforo (Mutex)
SemaphoreHandle_t xMutex;

// --- Tarea 1 ---
void Tarea1(void *pvParameters) {
  int contador = 80;
  char caracter = '+';
  String aux;
  
  for (;;) {
    // Intenta tomar el semáforo antes de usar el Serial
    if (xSemaphoreTake(xMutex, portMAX_DELAY) == pdTRUE) {
      aux = String("Tarea 1: " ) + String(" ") + String(contador) + String(" ");
      // Libera el semáforo para que otras tareas puedan imprimir
      xSemaphoreGive(xMutex);
    }
    Serial.print(aux);
    Serial.println(caracter);
    vTaskDelay(pdMS_TO_TICKS(1000)); // Espera 1000 ms
  }
}

// --- Tarea 2 ---
void Tarea2(void *pvParameters) {
  int contador = 81;
  char caracter = '-';
  String aux;
  
  for (;;) {
    // Intenta tomar el semáforo antes de usar el Serial
    if (xSemaphoreTake(xMutex, portMAX_DELAY) == pdTRUE) {
      aux = String("Tarea 2: " ) + String(" ") + String(contador) + String(" ");
      // Libera el semáforo para que otras tareas puedan imprimir
      xSemaphoreGive(xMutex);
    }
    Serial.print(aux);
    Serial.println(caracter);
    vTaskDelay(pdMS_TO_TICKS(1000)); 
  }
}

// --- Tarea 3 ---
void Tarea3(void *pvParameters) {
  int contador = 82;
  char caracter = '*';
  String aux;
  
  for (;;) {
    // Intenta tomar el semáforo antes de usar el Serial
    if (xSemaphoreTake(xMutex, portMAX_DELAY) == pdTRUE) {
      aux = String("Tarea 3: " ) + String(" ") + String(contador) + String(" ");
      // Libera el semáforo para que otras tareas puedan imprimir
      xSemaphoreGive(xMutex);
    }
    Serial.print(aux);
    Serial.println(caracter);
    vTaskDelay(pdMS_TO_TICKS(1000));
  }
}

// --- Tarea 4 ---
void Tarea4(void *pvParameters) {
  int contador = 83;
  char caracter = '#';
  String aux;
  
  for (;;) {
    // Intenta tomar el semáforo antes de usar el Serial
    if (xSemaphoreTake(xMutex, portMAX_DELAY) == pdTRUE) {
      aux = String("Tarea 4: " ) + String(" ") + String(contador) + String(" ");
      // Libera el semáforo para que otras tareas puedan imprimir
      xSemaphoreGive(xMutex);
    }
    Serial.print(aux);
    Serial.println(caracter);
    vTaskDelay(pdMS_TO_TICKS(1000));
  }
}

// --- Tarea 5 ---
void Tarea5(void *pvParameters) {
  int contador = 84;
  char caracter = '%';
  String aux;
  
  for (;;) {
    // Intenta tomar el semáforo antes de usar el Serial
    if (xSemaphoreTake(xMutex, portMAX_DELAY) == pdTRUE) {
      aux = String("Tarea 5: " ) + String(" ") + String(contador) + String(" ");
      // Libera el semáforo para que otras tareas puedan imprimir
      xSemaphoreGive(xMutex);
    }
    Serial.print(aux);
    Serial.println(caracter);
    vTaskDelay(pdMS_TO_TICKS(1000));
  }
}

void setup() {
  Serial.begin(115200);
  
  // 1. Crear el semáforo tipo Mutex
  xMutex = xSemaphoreCreateMutex();

  // Verificar que el semáforo se creó correctamente
  if (xMutex != NULL) {
    
    // 2. Crear las tareas
    // Parámetros: Función, Nombre, Tamaño de Pila, Parámetros, Prioridad, Handle de Tarea
    xTaskCreate(Tarea1, "Tarea_1", 2048, NULL, 1, NULL);
    xTaskCreate(Tarea2, "Tarea_2", 2048, NULL, 1, NULL);
    xTaskCreate(Tarea3, "Tarea_3", 2048, NULL, 1, NULL);
    xTaskCreate(Tarea4, "Tarea_4", 2048, NULL, 1, NULL);
    xTaskCreate(Tarea5, "Tarea_5", 2048, NULL, 1, NULL);
    
  } else {
    Serial.println("Error al crear el semáforo");
  }
}

void loop() {
  // En FreeRTOS sobre ESP32, el loop() corre como una tarea más.
  // La dejamos vacía o la eliminamos para no desperdiciar ciclos.
  vTaskDelete(NULL); 
}