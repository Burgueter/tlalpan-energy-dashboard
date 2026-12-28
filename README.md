# Tlalpan Energy Dashboard — Telemetría IoT Optimizada

Dashboard web **Zero-Dependency** y firmware de telemetría energética desarrollado para **Laboratorios Educativos · Alcaldía Tlalpan**. Mide voltaje, corriente, potencia y porcentaje de carga con un **Seeed Studio XIAO ESP32-C6 + sensor INA219**, publicando en **Firebase Realtime Database** y visualizando el nivel energético en tiempo real mediante el escudo de Tlalpan con simulación de fluido y burbujas en Canvas.

👉 **[Ver Demo Interactiva en Vivo (Simulación de Llenado)](https://burgueter.github.io/tlalpan-energy-dashboard/)**

---

## Características Principales

- **Demo interactiva de llenado (`docs/index.html`)**: simulación en tiempo real (60 FPS) del ciclo de carga de batería (11.0 V → 14.4 V) con animación volumétrica de 3 capas de olas y burbujas dentro del escudo de Tlalpan, control manual mediante slider, selector de velocidad (`1× / 2× / 3×`) y gráfica sparkline en vivo.
- **Zero-Dependency Frontend (`public/index.html`)**: CSS neumórfico optimizado (< 4 KB), gráfica de historial nativa en Canvas (< 1 KB) y conexión SSE (`EventSource`) directa a Firebase RTDB, eliminando ~2.6 MB de librerías externas (Tailwind CDN, Chart.js, Firebase JS SDK).
- **Ahorro extremo de cuota Firebase (< 10 GB/mes)**:
  - **Payload compacto (~32 B/tick)** + **Filtro Delta** en el firmware ESP32-C6 (solo transmite cambios significativos o latido cada 3.5 s).
  - **Page Visibility API**: cierra la conexión SSE al cambiar de pestaña o minimizar el navegador.
  - **Idle Guardian**: pausa la transmisión tras 10 minutos de inactividad con reactivación instantánea.
  - **Modo Eco (3 s)**: reduce la tasa de refresco un 66% desde el encabezado.

## Arquitectura

```
[XIAO ESP32-C6 + INA219] --HTTPS PUT (Delta / 1 Hz)--> [Firebase Realtime Database]
                                                               |
                                                      (Native SSE EventSource)
                                                               v
                                                [Dashboard Web Zero-Dependency]
                                                   (Firebase Hosting / Pages)
```

## Estructura del Proyecto

```text
Tlalpan_Dashboard/
├── docs/
│   ├── index.html                  # Demo interactiva en GitHub Pages (simulación de llenado)
│   └── logo-tlalpan.png            # Escudo / máscara de Tlalpan
├── public/
│   ├── index.html                  # Dashboard de producción (SSE en vivo con Firebase RTDB)
│   ├── 404.html
│   └── logo-tlalpan.png
├── firmware/
│   └── xiao_c6_ina219_telemetry.ino # Sketch Arduino para XIAO ESP32-C6 + INA219
├── firebase.json                   # Configuración de Firebase Hosting y caché
├── database.rules.json             # Reglas de Realtime Database
└── package.json
```

## Conexiones Hardware (XIAO ESP32-C6 + INA219)

| INA219 | XIAO ESP32-C6 |
|--------|---------------|
| `SDA`  | `D4` (GPIO22) |
| `SCL`  | `D5` (GPIO23) |
| `VCC`  | `3V3`         |
| `GND`  | `GND`         |

## Comparativa de Optimización de Datos

| Métrica | Versión Inicial (SDK + CDN) | Versión Optimizada (SSE Zero-Dep) |
|---|---|---|
| Peso inicial de carga | ~2.6 MB | **< 45 KB** |
| Payload por lectura | ~165 bytes | **~32 bytes** (`{v, i, c, p}`) |
| Pestañas en segundo plano | Streaming continuo | **0 bytes** (*Page Visibility API*) |
| Clientes simultáneos (plan gratis) | ~20–40 | **> 200 simultáneos** |

## Ejecución Local

```bash
python3 -m http.server 8000
```

- Demo simulada: `http://localhost:8000/docs/`
- Dashboard en vivo (Firebase): `http://localhost:8000/public/`
