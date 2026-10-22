#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64

// Pines I2C para ESP32-S3 y pin del sensor
#define OLED_SDA 8
#define OLED_SCL 9
#define ANALOG_PIN 10 

// Rango de temperatura a graficar en el eje Y (en °C)
// Modifica estos valores según lo que vayas a medir
#define TEMP_MIN 0
#define TEMP_MAX 250

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);
int valoresY[SCREEN_WIDTH];

void setup() {
  Serial.begin(115200);
  Wire.begin(OLED_SDA, OLED_SCL);

  if(!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println(F("Fallo al iniciar SSD1306 OLED"));
    for(;;);
  }

  analogReadResolution(12); // Resolución de 12 bits (0-4095)

  // Llenar gráfica inicialmente en la parte inferior (TEMP_MIN)
  for(int i = 0; i < SCREEN_WIDTH; i++) {
    valoresY[i] = SCREEN_HEIGHT - 1;
  }

  display.clearDisplay();
  display.display();
}

void loop() {
  int lectura = analogRead(ANALOG_PIN);

  // 1. Convertir la lectura a Voltaje (0 a 3.3V)
  float voltaje = (lectura / 4095.0) * 3.3;

  // 2. Convertir Voltaje a Temperatura (Ejemplo para sensor LM35)
  // El LM35 entrega 10mV (0.01V) por cada grado Celsius
  float temperatura = voltaje / 0.01; 

  // Si usas un termistor NTC o un DHT11/22, la conversión de arriba cambia.

  // 3. Limitar y mapear la temperatura a la pantalla (Eje Y)
  // constrain() evita que la línea se dibuje fuera de la pantalla si hay picos
  float tempLimitada = constrain(temperatura, TEMP_MIN, TEMP_MAX);
  int y = map(tempLimitada, TEMP_MIN, TEMP_MAX, SCREEN_HEIGHT - 1, 0);

  // 4. Desplazar el arreglo (El eje X representa el tiempo t)
  for (int i = 0; i < SCREEN_WIDTH - 1; i++) {
    valoresY[i] = valoresY[i + 1];
  }
  valoresY[SCREEN_WIDTH - 1] = y;
// ... (código anterior de lecturas analógicas)

  display.clearDisplay();

  // --- NUEVO: DIBUJAR EJES X e Y ---
  // Eje Y (Línea vertical en el pixel X=0, desde Y=0 hasta abajo)
  display.drawFastVLine(0, 0, SCREEN_HEIGHT, SSD1306_WHITE);
  
  // Eje X (Línea horizontal en el borde inferior Y=63, desde X=0 hasta la derecha)
  display.drawFastHLine(0, SCREEN_HEIGHT - 1, SCREEN_WIDTH, SSD1306_WHITE);

  // Pequeñas marcas (ticks) en el eje Y para darle estilo de gráfica real
  display.drawFastHLine(0, 0, 3, SSD1306_WHITE);                 // Marca superior (Temperatura Máxima)
  display.drawFastHLine(0, SCREEN_HEIGHT / 2, 3, SSD1306_WHITE); // Marca central (Temperatura Media)

  // 5. Dibujar la curva de temperatura
  // Empezamos en i=1 para que la curva no se superponga exactamente sobre el eje Y
  for (int i = 1; i < SCREEN_WIDTH - 1; i++) {
    display.drawLine(i, valoresY[i], i + 1, valoresY[i + 1], SSD1306_WHITE);
  }

  // 6. Dibujar el valor numérico en la esquina superior izquierda
  // La caja negra borra el pedazo de eje Y que pasa por ahí para que el texto sea legible
  display.fillRect(0, 0, 45, 12, SSD1306_BLACK); 
  
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  display.print(temperatura, 1);
  display.print(" C");

  display.display();

  delay(50); 
}
 /* display.clearDisplay();

  // 5. Dibujar la curva de temperatura
  for (int i = 0; i < SCREEN_WIDTH - 1; i++) {
    display.drawLine(i, valoresY[i], i + 1, valoresY[i + 1], SSD1306_WHITE);
  }

  // 6. Dibujar el valor numérico en la esquina superior izquierda
  // Primero dibujamos una caja negra para que la línea no atraviese los números
  display.fillRect(0, 0, 45, 12, SSD1306_BLACK); 
  
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  display.print(temperatura, 1); // El ", 1" indica que queremos 1 decimal
  display.print(" C");

  display.display();

  // El delay define tu escala de tiempo (Eje X)
  // 50ms significa que toda la pantalla (128 pixeles) representa ~6.4 segundos
  delay(50); 
}*/