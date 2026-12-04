#if CONFIG_FREERTOS_UNICORE
static const BaseType_t app_cpu = 0;
#else
static const BaseType_t app_cpu = 1;
#endif

#define led 2

TimerHandle_t xblink;

void setup() {
  // put your setup code here, to run once:
  Serial.begin(115200);
  pinMode(led,OUTPUT);

  xblink = xTimerCreate("blink",
                        pdMS_TO_TICKS(500),
                        pdTRUE,
                        NULL,
                        blinkFc
                        );
  if(xblink != NULL) xTimerStart(xblink,0);
// xTimerStart(tiempo de espera en ticks);
// xTimerStop(tiempo de espera en ticks);
// xTimerReset(tiempo de espera en ticks);

}

void blinkFc(TimerHandle_t xTimer){
  digitalWrite(led,!digitalRead(led));
}

void loop() {
  // put your main code here, to run repeatedly:

}
