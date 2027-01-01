import type { Dict } from "./en";

export const es: Dict = {
  meta: {
    title: "EXCALIBUR Control Center — telemetría de solo lectura para portátiles EXCALIBUR",
    description:
      "App nativa en Qt6 de telemetría de solo lectura para portátiles CASPER EXCALIBUR en Linux: temperatura de CPU/GPU, RPM de ventiladores, información del sistema y un informe de diagnóstico exportable. Sin root, sin control de hardware.",
    ogTitle: "EXCALIBUR Control Center — telemetría de hardware de solo lectura",
    ogDescription:
      "Telemetría térmica y de refrigeración de solo lectura para portátiles CASPER EXCALIBUR en Linux.",
  },

  nav: {
    telemetry: "Telemetría",
    readonly: "Solo lectura",
    architecture: "Arquitectura",
    download: "Descargar",
    compatibility: "Compatibilidad",
    github: "GitHub",
    get: "Obtener",
    language: "Idioma",
    openMenu: "Abrir menú",
    closeMenu: "Cerrar menú",
    home: "EXCALIBUR Control Center — inicio",
    repoLink: "Repositorio en GitHub",
    primary: "Navegación principal",
  },

  hero: {
    kicker: "Telemetría de hardware de solo lectura para Linux",
    titleA: "Tu hardware.",
    titleB: "Claramente entendido.",
    lead:
      "Una app nativa en Qt6 que lee la temperatura, los ventiladores y la telemetría del sistema que tu portátil CASPER EXCALIBUR ya expone en Linux: temperaturas de CPU y GPU, RPM de ventiladores, detalles de hardware y kernel, y un informe de diagnóstico exportable.",
    ctaExplore: "Explorar la telemetría",
    ctaDownload: "Descargar",
    scroll: "Ir a la telemetría",
    metaLabel: "De un vistazo",
    facts: [
      "Temperatura CPU / GPU",
      "RPM del ventilador",
      "Historial de 60 segundos",
      "Exportación de diagnóstico",
      "Sin root",
      "Iluminación RGB con kill switch",
    ],
    shotTitle: "Panel",
    shotAlt:
      "Panel de la app: temperaturas de CPU y GPU con historial de 60 segundos y velocidad del ventilador en RPM",
  },

  story: {
    heading: "Telemetría que se ve",
    lead:
      "Cada escena es la app real leyendo hardware real. Recorre las cuatro pantallas: el texto y la captura cambian a la vez.",
    scenesLabel: "Escenas de telemetría",
    sceneLabel: "Escena",
    prev: "Escena anterior",
    next: "Escena siguiente",
    of: "de",
    scenes: {
      dashboard: {
        title: "Conoce tus temperaturas",
        body:
          "Las temperaturas de CPU y GPU encabezan el panel, con un historial móvil de 60 segundos para ver la tendencia de un vistazo.",
        alt: "Pantalla del panel con temperaturas de CPU y GPU, gráficas de historial y RPM del ventilador",
      },
      cooling: {
        title: "Mira la telemetría de refrigeración",
        body:
          "Cada canal combina su temperatura con la velocidad del ventilador en RPM y traza ambos en el tiempo, para ver cómo responde la refrigeración a la carga.",
        alt: "Pantalla de refrigeración con temperatura por canal e historial de velocidad del ventilador",
      },
      device: {
        title: "Entiende tu sistema",
        body:
          "Modelo, placa, BIOS y kernel provienen del propio sistema, junto a la interfaz de telemetría que expone el controlador.",
        alt: "Pantalla de dispositivo con modelo, placa, BIOS, kernel y el controlador de telemetría",
      },
      diagnostics: {
        title: "Diagnóstico cuando lo necesitas",
        body:
          "Una exportación reúne la app, el sistema, el kernel, el estado de la telemetría, el mapa de sensores y el historial reciente en un JSON portátil.",
        alt: "Pantalla de diagnóstico con secciones de aplicación, sistema y telemetría y un botón de exportar",
      },
    },
  },

  readonly: {
    heading: "Lee, no controles.",
    lead:
      "La telemetría sigue siendo de solo lectura. La iluminación RGB y el perfil de energía funcionan de serie detrás de kill switches en tiempo de ejecución — validados, reversibles y sin controlar nunca la velocidad del ventilador.",
    messages: [
      {
        title: "Telemetría de solo lectura",
        body: "Cada valor de telemetría procede de una fuente de solo lectura. Los comandos de iluminación se validan y pueden detenerse con un kill switch en tiempo de ejecución.",
      },
      {
        title: "Una sola fuente de telemetría",
        body: "La interfaz lee un único dispositivo hwmon/sysfs de solo lectura expuesto por el controlador.",
      },
      {
        title: "Con puertas y reversible",
        body: "Cada escritura se valida; el perfil de energía se verifica leyendo de vuelta y cada puerta puede cerrarse en tiempo de ejecución con un kill switch.",
      },
    ],
    gates: {
      title: "Puertas de escritura opcionales",
      lead: "Tres parámetros independientes del controlador — por defecto 2 (activado) y escribibles en tiempo de ejecución como kill switch.",
      items: [
        { name: "read_config", desc: "Configuración de solo lectura: id de placa y modo de energía actual. Solo GET. 2 activado (por defecto)." },
        { name: "power_write", desc: "Perfil de modo PC. 2 activado (por defecto) · 1 un solo disparo · 0 desactivado." },
        { name: "rgb_write", desc: "Comando LED RGB. 2 activado (por defecto) · 1 un solo disparo · 0 desactivado." },
      ],
      kill: { name: "echo 0", desc: "Detiene toda escritura de inmediato — sin recargar el módulo." },
    },
    diagram: {
      caption: "La telemetría fluye en una dirección — de los sensores a la pantalla.",
      boundary: "LÍMITE DE SOLO LECTURA",
      direction: "ruta de lectura unidireccional",
      sensors: "Sensores de hardware",
      sensorsSub: "EC / térmico",
      driver: "excalibur-wmi",
      driverSub: "WMI · kernel",
      hwmon: "hwmon / sysfs",
      hwmonSub: "solo lectura",
      app: "Aplicación Qt6",
      appSub: "único límite de lectura",
    },
  },

  arch: {
    heading: "Cómo funciona",
    lead: "Cuatro etapas, según el código fuente y el README del proyecto.",
    stages: {
      driver: {
        title: "Controlador de kernel EXCALIBUR WMI",
        body:
          "Un pequeño módulo de kernel de solo lectura, excalibur-wmi, habla con la interfaz WMI del portátil y registra un dispositivo hwmon estándar.",
        code: "excalibur_wmi · WMI GET",
      },
      hwmon: {
        title: "hwmon / sysfs de solo lectura",
        body:
          "El kernel expone las lecturas como archivos sysfs normales bajo un dispositivo llamado excalibur_g870 — la única interfaz sin privilegios que lee la app.",
        code: "temp1_input · fan1_input",
      },
      app: {
        title: "Aplicación de escritorio Qt6",
        body:
          "Un único límite de lectura descubre el dispositivo por nombre y lo lee con un temporizador. Todas las páginas se alimentan de un estado de telemetría único.",
        code: "HwmonClient → TelemetryModel",
      },
      output: {
        title: "Monitorización y diagnóstico",
        body:
          "Las vistas muestran la instantánea en vivo; Diagnóstico convierte ese mismo estado en un informe JSON portátil para soporte.",
        code: "Panel · Refrigeración · Dispositivo · Diagnóstico",
      },
    },
  },

  diag: {
    heading: "Cuando algo no cuadra, tienes pruebas.",
    lead:
      "Diagnóstico reúne todo lo que la app sabe en una vista y lo exporta como JSON, para que un informe lleve evidencia y no suposiciones.",
    points: [
      "Identidad del sistema y del kernel — SO, kernel, arquitectura, escritorio y tipo de sesión.",
      "Telemetría de hardware realmente alcanzable — canales de temperatura y ventilador, o un honesto «no disponible».",
      "Historial reciente, con ventana de los últimos sesenta segundos.",
      "Una exportación para adjuntar a un informe — sin variables de entorno ni credenciales.",
    ],
    schemaNote: "Esquema representativo — nombres de campo reales de la app; los valores son de ejemplo.",
    shotTitle: "Diagnóstico",
    shotAlt: "Pantalla de diagnóstico con secciones de aplicación, sistema y telemetría y un botón de exportar",
  },

  downloads: {
    heading: "Descargar",
    lead:
      "Todo lo de abajo forma parte de la versión v{version}: deja que el instalador elija los paquetes por ti, o descárgalos tú mismo.",
    selectorLabel: "Elige tu plataforma",
    manualTitle: "O descarga un paquete tú mismo",
    manualLead:
      "Los paquetes de Debian y Ubuntu se compilan contra versiones distintas de Qt, así que elige el que coincida con tu sistema.",
    install: {
      badge: "Vía más rápida",
      title: "Instalación rápida",
      lead:
        "Un comando en tu terminal: el instalador detecta tu distribución, descarga los paquetes de la versión correspondiente y verifica sus sumas SHA-256 antes de instalar nada.",
      distrosLabel: "Distribuciones que admite el instalador",
      commandLabel: "Comando de terminal",
      copy: "Copiar comando",
      copiedButton: "Copiado",
      copied: "Comando copiado al portapapeles.",
      copyError: "Error al copiar. El comando está seleccionado — pulsa Ctrl+C para copiarlo.",
      commandHint: "Copia las tres líneas: descargar, revisar, instalar.",
      sumsLink: "Sumas SHA-256",
      notes: [
        "Compatible: Arch Linux y CachyOS, Debian 13 (trixie), Ubuntu 24.04 LTS. Cualquier otra distribución se rechaza antes de instalar nada.",
        "El script nunca llama a sudo por sí mismo. Muestra cada comando que va a ejecutar; la última línea de arriba usa sudo porque el gestor de paquetes necesita root.",
        "El controlador se compila localmente con DKMS, así que requiere kernel 7.2 o superior y sus headers correspondientes.",
        "Carga el módulo después con sudo modprobe excalibur_wmi (o reinicia) para obtener telemetría en vivo.",
        "¿Quieres verlo antes? ./install.sh --check informa de lo que se instalaría — sin root y sin instalar nada.",
      ],
    },
    download: "Descargar",
    checksums: "Sumas de verificación",
    files: "Archivos",
    fileCount: "{count} archivos",
    releasePage: "Página de la versión",
    sourceArchive: "Archivo fuente (GUI + fuente del controlador, requiere compilar)",
    otherSource: "Otros / Fuente",
    appimageNoDriver: "Así se ve la app cuando el controlador no está instalado.",
    all: "Todas las descargas",
    shaLabel: "SHA-256 (clic para copiar)",
    shaCopied: "SHA-256 copiado",
    groups: {
      ui: "Interfaz",
      driver: "Controlador (necesario para telemetría en vivo)",
    },
    driverArchNote: "El paquete de Arch ya incluye el controlador.",
    driverPrereq: "El controlador requiere kernel 7.2+, dkms y los headers del kernel.",
    driverWithDriver: "Con el controlador instalado, el AppImage funciona como interfaz portátil.",
    fileLabels: {
      sourceBundle: "GUI + fuente del controlador, requiere compilar",
    },
    packages: {
      arch: {
        title: "Arch Linux / CachyOS",
        desc: "Un paquete nativo con la GUI Qt6 y el controlador integrado excalibur-wmi de solo lectura como DKMS.",
        note: "pacman solo lo instala si el Qt del sistema es al menos tan nuevo como el de la compilación.",
      },
      debian: {
        title: "Debian 13 (trixie)",
        desc: "Un paquete de GUI más un paquete de fuentes DKMS aparte, compilado contra el Qt propio de Debian 13. Instala ambos para la telemetría.",
        note: "Estos paquetes son solo para Debian 13. Para Ubuntu 24.04, usa los paquetes de la pestaña Ubuntu.",
      },
      ubuntu: {
        title: "Ubuntu 24.04 LTS (noble)",
        desc: "Compilado aparte para el Qt propio de Ubuntu 24.04. Instala ambos paquetes para la telemetría.",
        note: "Estos paquetes son solo para Ubuntu 24.04. Para Debian 13, usa los paquetes de la pestaña Debian.",
      },
      appimage: {
        title: "AppImage portátil",
        desc: "Una GUI Qt6 en un solo archivo para cualquier escritorio con glibc ≥ 2.35. Sin root y sin escribir en el sistema — pero solo GUI.",
        note: "",
      },
    },
  },

  compat: {
    heading: "Compatibilidad",
    lead: "Lo que se ha probado se marca como verificado; el resto se dice claramente.",
    rows: {
      hardware: { label: "CASPER EXCALIBUR G870 / NLXB 001", tag: "Objetivo principal" },
      primaryDistro: { label: "CachyOS / Arch Linux", tag: "Verificado" },
      publishedPackages: { label: "Debian 13 · Ubuntu 24.04", tag: "Publicados" },
      appimage: { label: "AppImage (solo GUI)", tag: "Disponible" },
      kernel72: { label: "Kernel 7.2.x (API WMI wmidev_*)", tag: "Verificado" },
      kernel618: { label: "Kernel 6.18.x LTS", tag: "No compatible" },
      fedora: { label: "RPM de Fedora", tag: "No publicado" },
    },
    note:
      "El controlador necesita la API WMI del kernel disponible en la serie 7.2.x: no compila en 6.18.x LTS y el RPM de Fedora no se publica. El AppImage solo incluye la GUI.",
  },

  final: {
    heading: "Mira tu sistema con más claridad.",
    lead:
      "Telemetría de solo lectura para portátiles CASPER EXCALIBUR en Linux — nativa, sin privilegios y honesta sobre lo que puede hacer.",
    primary: "Descargar",
    secondary: "Explorar el código",
  },

  footer: {
    tagline: "Un centro de control de telemetría de solo lectura para portátiles CASPER EXCALIBUR en Linux.",
    project: "Proyecto",
    downloadCol: "Descargar",
    legalCol: "Legal",
    repo: "Repositorio en GitHub",
    releases: "Versiones",
    readme: "README",
    issues: "Informar de un problema",
    packages: "Paquetes y AppImage",
    compatibility: "Compatibilidad",
    architecture: "Arquitectura",
    license: "Licencia (GPL-2.0-only)",
    diagnostics: "Diagnóstico y soporte",
    notAffiliated: "No afiliado ni respaldado por CASPER.",
    noTracking: "Escaparate estático — sin rastreo ni cookies.",
    copyright: "© {year} EXCALIBUR Control Center · GPL-2.0-only",
    credit: "Hecho por",
  },

  a11y: {
    skip: "Saltar al contenido",
    enlarge: "Ampliar captura",
    close: "Cerrar",
    lightbox: "Captura ampliada",
  },
};
