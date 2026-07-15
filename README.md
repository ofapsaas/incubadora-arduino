# 🐣 Incubadora Vikinga — SS Gallina Picona

**Proyecto de incubadora automática con Arduino Uno, control PID, volteo por parrilla de arrastre, y perfiles intercambiables (gallina, codorniz, pato).**

## 📋 Materiales

### ✅ Ya tienen
| Componente | Uso |
|---|---|
| Arduino Uno R3 SMD | Cerebro |
| LCD 16x2 I2C | Display |
| DHT11 | Sensor temperatura/humedad |
| Motor Shield L293D | Driver para motor de volteo |
| Cooler 12V | Ventilación |
| Lámpara 220V | Calefacción |
| Motorcito lectora CD | Mecanismo de volteo |
| Cargador USB 5V | Fuente Arduino |

### 🔧 Falta agregar (cirujeable / bajo costo)
| Componente | Precio estimado | Dónde |
|---|---|---|
| **SSR (Solid State Relay)** 2A/220V | ~$3,000 | ML: "SSR 2A 220V módulo relé estado sólido" |
| **Cable 220V + enchufe** | ~$1,500 | Ferretería |
| **Caja de telgopor** 40×30×30cm | $0 (cirujeo) | Verdulería/pescadería |
| **Fuente 12V** (para cooler) | $0 | Transformador viejo de router |
| **Cables Dupont** + protoboard | ~$1,000 | ML |

## 🔌 Conexiones

```
┌─────────────────────────────────────────────────┐
│                  ARDUINO UNO                    │
├─────────┬───────────────────────────────────────┤
│ Pin 2   │ DHT11 (DATA)                         │
│ Pin 3   │ Botón SET (con pull-up interno)      │
│ Pin 4   │ Botón +   (con pull-up interno)      │
│ Pin 5   │ Botón -   (con pull-up interno)      │
│ Pin 6   │ Buzzer (+) (opcional)                │
│ Pin 9   │ SSR (control lámpara 220V)           │
│ Pin 10  │ Cooler 12V (vía relay o MOSFET)      │
│ A4(SDA) │ LCD I2C SDA                          │
│ A5(SCL) │ LCD I2C SCL                          │
├─────────┴───────────────────────────────────────┤
│ MOTOR SHIELD L293D (stackeado)                  │
├─────────┬───────────────────────────────────────┤
│ CH A    │ Motor DC de volteo                    │
│ PWM A=11│ Velocidad motor                       │
│ Dir1=12 │ Dirección                             │
│ Dir2=13 │ Dirección                             │
└─────────┴───────────────────────────────────────┘
```

## 🎮 Cómo funciona

### Display (modo normal)
```
Línea 1: > 37.2°C H 50%   
Línea 2: Gallina  37.5°C    
         ^^^^^^^  ^^^^^^
         perfil   temp objetivo
         
Indicadores: > = SSR on | ! = cooler on | ~ = volteando
```

### Controles
| Botón | Función |
|---|---|
| **SET** | Entrar al menú / Confirmar / Avanzar |
| **+** | Subir valor / Siguiente perfil |
| **-** | Bajar valor / Anterior perfil |

### Menú
1. **Perfil** → Gallina / Codorniz / Pato
2. **Temp offset** → Ajuste fino ±°C
3. **Humedad objetivo** → Info nomás
4. **Intervalo volteo** → Cada N horas (1-12)
5. **Info** → Versión

## 🐔 Perfiles de incubación

| Ave | Temp °C | Humedad % | Volteo c/ | Lockdown (día) |
|---|---|---|---|---|
| Gallina 🐔 | 37.5 | 45-55% | 6h | 18 |
| Codorniz 🥚 | 37.8 | 55-65% | 4h | 15 |
| Pato 🦆 | 37.5 | 55-70% | 6h | 25 |

En **lockdown** (últimos 3 días), la humedad sube automáticamente +15%
para ayudar a la eclosión — y el volteo se detiene.

## 🔧 Mecanismo de volteo (parrilla de arrastre)

La forma más simple con los materiales que tienen:

```
    ┌──────────────────────┐
    │  🥚🥚🥚🥚🥚🥚🥚🥚🥚🥚  │  Parrilla (malla/rallador)
    │  ═══════════════════  │  Varilla guía
    │  🔩----------------  │  Crank (excéntrico)
    │        ○             │  Motor DC
    └──────────────────────┘
```

1. El motor gira un **crank excéntrico** (varilla doblada)
2. El crank empuja/jala la **parrilla de ida y vuelta**
3. La parrilla **arrastra los huevos** que ruedan suavemente
4. Cada ciclo: 3s adelante → pausa → 3s atrás (balanceo completo)

**Alternativa cirujeada:** mismo motorcito de lectora CD con una ruedita excéntrica
pegada con silicona caliente. Si zafa, zafa.

## 📥 Instalación

1. Abrí `firmware/incubadora.ino` en Arduino IDE
2. Instalá las librerías:
   - `LiquidCrystal_I2C` (by Frank de Brabander)
   - `DHT sensor library` (by Adafruit)
   - `Wire` + `EEPROM` (built-in)
3. Conectá Arduino por USB
4. Compilá y subí (`Ctrl+U`)

## 📊 Monitor serie

Mandale `i` para ver estado en cualquier momento:

```
TEMP:37.2
HUM:50
SSR:1
COOL:0
PROF:Gallina
TT:37.5
PID T:37.2 Tgt:37.5 Err:-0.30 Out:12.3 SSR:1
```

## ⚡ Testing (IMPORTANTE)

**NUNCA poner huevos fértiles directo.** Secuencia correcta:

1. ✅ Arduino + sensores funcionando → ver display estable
2. ✅ Lámpara + SSR: que caliente y corte correctamente
3. ✅ Volteo: que el mecanismo mueva la parrilla sin atascos
4. ✅ Ciclo de 24h con huevos de supermercado
5. ✅ Estabilidad térmica: ±0.3°C por al menos 12h
6. ✅ 🐣 Recién ahí: huevos fértiles

---

*Hecho con 💚 por 🌑 Ofap para la SS Gallina Picona ⚔️🐔*
