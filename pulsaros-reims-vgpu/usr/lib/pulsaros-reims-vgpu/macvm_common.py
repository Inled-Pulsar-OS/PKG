#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Shared bits for the MacOS app: translations, CSS, threads and dialogs."""

import locale
import os
import threading

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
from gi.repository import Adw, Gdk, GLib, Gtk  # noqa: E402

SUPPORTED = ("en", "es", "fr", "it")


def _detect_language():
    """The first supported language named by the session's locale."""
    for name in ("LANGUAGE", "LC_ALL", "LC_MESSAGES", "LANG"):
        value = os.environ.get(name) or ""
        for candidate in value.split(":"):
            code = candidate.split(".")[0].split("_")[0].strip().lower()
            if code in SUPPORTED:
                return code
    try:
        value = locale.getlocale()[0] or ""
    except Exception:  # noqa: BLE001
        value = ""
    code = value.split(".")[0].split("_")[0].strip().lower()
    return code if code in SUPPORTED else "en"


_LANGUAGE = _detect_language()

_ES = {
    'A newer reims engine is available': 'Hay un motor reims más nuevo disponible',
    'The engine in use is out of date compared with the official reims-vgpu repository.': 'El motor que se usa está obsoleto respecto al repositorio oficial de reims-vgpu.',
    'Update engine': 'Actualizar motor',
    'Updating the engine…': 'Actualizando el motor…',
    'Engine updated. New VM starts use it.': 'Motor actualizado. Las próximas veces que arranques una VM lo usará.',
    'Engine update failed; the current engine was kept': 'Falló la actualización; se mantiene el motor actual',
    'Updating needs git, cargo and patch (missing: %s)': 'Actualizar necesita git, cargo y patch (faltan: %s)',
    'Later': 'Más tarde',
    "MacOS": "MacOS",
    "Settings": "Ajustes",
    "New VM": "Nueva VM",
    "Virtual machines": "Máquinas virtuales",
    "started and configured through reims-ctl": (
        "arrancadas y configuradas mediante reims-ctl"
    ),
    "Refresh": "Actualizar",
    "No virtual machines yet": "Aún no hay máquinas virtuales",
    "Create a macOS virtual machine to get started.": (
        "Crea una máquina virtual macOS para empezar."
    ),
    "Create a virtual machine": "Crear una máquina virtual",
    "running": "en ejecución",
    "stopped": "detenida",
    "broken": "dañada",
    "Start": "Arrancar",
    "Stop": "Apagar",
    "More": "Más",
    "QEMU log": "Registro de QEMU",
    "Serial console": "Consola serie",
    "QEMU command": "Comando de QEMU",
    "Delete…": "Eliminar…",
    "Delete “%s”?": "¿Eliminar «%s»?",
    "Its disk and settings are deleted too. This cannot be undone.": (
        "También se borran su disco y sus ajustes. No se puede deshacer."
    ),
    "Delete": "Eliminar",
    "Cancel": "Cancelar",
    "Power off now": "Apagar a la fuerza",
    "Power off now?": "¿Apagar a la fuerza?",
    "The guest is powered off at once, as if the cable were pulled. Unsaved "
    "work in macOS is lost.": (
        "El invitado se apaga al instante, como si se cortara la corriente. "
        "Se pierde el trabajo sin guardar en macOS."
    ),
    "Power off": "Apagar",
    "Starting %s…": "Arrancando %s…",
    "%s started": "%s arrancada",
    "Stopping %s…": "Apagando %s…",
    "%s stopped": "%s apagada",
    "%s deleted": "%s eliminada",
    "Normal window": "Ventana normal",
    "Borderless fullscreen": "Pantalla completa sin bordes",
    "Settings of %s": "Ajustes de %s",
    "Resources": "Recursos",
    "CPU cores": "Núcleos de CPU",
    "Memory": "Memoria",
    "in GB; this host has %d GB": "en GB; este equipo tiene %d GB",
    "Display": "Pantalla",
    "Resolution": "Resolución",
    "the size the window opens at; the guest follows the window": (
        "el tamaño con el que se abre la ventana; el invitado la sigue"
    ),
    "Window mode": "Modo de ventana",
    "borderless fills the whole screen, with no title bar or borders (Ctrl+Alt+F leaves it)": (
        "sin bordes ocupa toda la pantalla, sin barra de título ni bordes (se sale con Ctrl+Alt+F)"
    ),
    "macOS decides it: with no driver for VMware SVGA the guest keeps the size it boots with": (
        "lo decide macOS: sin controlador para VMware SVGA, el invitado conserva el "
        "tamaño con el que arranca"
    ),
    "the guest keeps its own size, so fullscreen scales the picture and may leave black bars": (
        "el invitado conserva su tamaño, así que la pantalla completa escala la imagen "
        "y puede dejar bandas negras"
    ),
    "Devices": "Dispositivos",
    "Audio": "Audio",
    "Sound and microphone in the guest": "Sonido y micrófono en el invitado",
    "Network": "Red",
    "user-mode networking (NAT)": "red de modo usuario (NAT)",
    "Save": "Guardar",
    "Saved. They apply at the next start.": "Guardado. Se aplican en el próximo arranque.",
    "New virtual machine": "Nueva máquina virtual",
    "macOS": "macOS",
    "Version": "Versión",
    "the macOS that reims-ctl downloads from Apple and installs": (
        "el macOS que reims-ctl descarga de Apple e instala"
    ),
    "Offline installer": "Instalador sin conexión",
    "one whole release (13 to 20 GB) that installs without a network": (
        "una versión completa (13 a 20 GB) que se instala sin red"
    ),
    "Name": "Nombre",
    "letters, digits, - _ and . ; empty names it after the macOS version": (
        "letras, dígitos, - _ y . ; vacío la nombra según la versión de macOS"
    ),
    "Disk size": "Tamaño del disco",
    "in GB; it only takes what the guest writes": (
        "en GB; solo ocupa lo que escribe el invitado"
    ),
    "Graphics": "Gráficos",
    "reims-vgpu on the host's Vulkan driver, accelerated": (
        "reims-vgpu sobre el controlador Vulkan del equipo, acelerado"
    ),
    "QEMU's VMware SVGA: no acceleration on this computer, whose QEMU "
    "does not carry reims-vgpu's GPU device": (
        "VMware SVGA de QEMU: sin aceleración en este equipo, cuyo QEMU no "
        "incluye el dispositivo GPU de reims-vgpu"
    ),
    "Start it once created": "Arrancarla al crearla",
    "Create virtual machine": "Crear máquina virtual",
    "Creating %s…": "Creando %s…",
    "The installer is downloaded from Apple: this can take a while.": (
        "El instalador se descarga de Apple: esto puede tardar."
    ),
    "Progress": "Progreso",
    "Details": "Detalles",
    "Back": "Volver",
    "Diagnosis": "Diagnóstico",
    "System diagnosis": "Diagnóstico del sistema",
    "Checks that this computer can run macOS with graphics acceleration: "
    "KVM, Vulkan, the GPU, udmabuf, QEMU and reims-util.": (
        "Comprueba que este equipo puede ejecutar macOS con aceleración gráfica: "
        "KVM, Vulkan, la GPU, udmabuf, QEMU y reims-util."
    ),
    "Status": "Estado",
    "Diagnosis not run yet": "Todavía no se ha ejecutado el diagnóstico",
    "Run diagnosis": "Ejecutar diagnóstico",
    "Running diagnosis…": "Ejecutando diagnóstico…",
    "Everything is ready: this computer can run macOS VMs.": (
        "Todo listo: este equipo puede ejecutar máquinas virtuales macOS."
    ),
    "%d check failed.": "%d comprobación ha fallado.",
    "%d checks failed.": "%d comprobaciones han fallado.",
    "The diagnosis reported problems.": "El diagnóstico ha encontrado problemas.",
    "Diagnosis finished": "Diagnóstico terminado",
    "The diagnosis found problems": "El diagnóstico ha encontrado problemas",
    "See details": "Ver detalles",
    "Output": "Resultado",
    "The built-in reims-ctl is missing": "Falta el reims-ctl incluido en la app",
    "reims-ctl and reims-util come inside this package, so nothing is "
    "downloaded at run time. If they do not appear, the installation is "
    "incomplete: reinstall MacOS from Pulsar Store.": (
        "reims-ctl y reims-util vienen dentro de este paquete, así que no se descarga "
        "nada al ejecutarla. Si no aparecen, la instalación está incompleta: "
        "reinstala MacOS desde Pulsar Store."
    ),
    "Search again": "Volver a buscar",
    "reims-ctl found": "reims-ctl encontrado",
    "reims-ctl is not installed": "reims-ctl no está instalado",
    "bundled with the app (updated with Pulsar OS)": (
        "incluido con la app (se actualiza con Pulsar OS)"
    ),
    "Name is required.": "El nombre es obligatorio.",
    "The name can only hold letters, digits, - _ and .": (
        "El nombre solo puede tener letras, dígitos, - _ y ."
    ),
    "A VM with that name already exists.": "Ya existe una VM con ese nombre.",
    "VM created": "VM creada",
    "reims-ctl failed": "reims-ctl ha fallado",
    "Close": "Cerrar",
    "reims-util could not be queried; showing the versions reims-ctl knows.": (
        "No se pudo consultar reims-util; se muestran las versiones que conoce reims-ctl."
    ),
    "Engine": "Motor",
}

_FR = {
    'A newer reims engine is available': 'Un moteur reims plus récent est disponible',
    'The engine in use is out of date compared with the official reims-vgpu repository.': 'Le moteur utilisé est obsolète par rapport au dépôt officiel reims-vgpu.',
    'Update engine': 'Mettre à jour le moteur',
    'Updating the engine…': 'Mise à jour du moteur…',
    'Engine updated. New VM starts use it.': "Moteur mis à jour. Les prochains démarrages de VM l'utiliseront.",
    'Engine update failed; the current engine was kept': 'Échec de la mise à jour ; le moteur actuel est conservé',
    'Updating needs git, cargo and patch (missing: %s)': 'La mise à jour nécessite git, cargo et patch (manquant : %s)',
    'Later': 'Plus tard',
    "MacOS": "MacOS",
    "Settings": "Paramètres",
    "New VM": "Nouvelle VM",
    "Virtual machines": "Machines virtuelles",
    "started and configured through reims-ctl": (
        "démarrées et configurées avec reims-ctl"
    ),
    "Refresh": "Actualiser",
    "No virtual machines yet": "Aucune machine virtuelle pour le moment",
    "Create a macOS virtual machine to get started.": (
        "Créez une machine virtuelle macOS pour commencer."
    ),
    "Create a virtual machine": "Créer une machine virtuelle",
    "running": "en cours",
    "stopped": "arrêtée",
    "broken": "en panne",
    "Start": "Démarrer",
    "Stop": "Arrêter",
    "More": "Plus",
    "QEMU log": "Journal de QEMU",
    "Serial console": "Console série",
    "QEMU command": "Commande QEMU",
    "Delete…": "Supprimer…",
    "Delete “%s”?": "Supprimer « %s » ?",
    "Its disk and settings are deleted too. This cannot be undone.": (
        "Son disque et ses paramètres sont aussi supprimés. Action irréversible."
    ),
    "Delete": "Supprimer",
    "Cancel": "Annuler",
    "Power off now": "Forcer l'arrêt",
    "Power off now?": "Forcer l'arrêt ?",
    "The guest is powered off at once, as if the cable were pulled. Unsaved "
    "work in macOS is lost.": (
        "L'invité est coupé immédiatement, comme si le câble était arraché. "
        "Le travail non enregistré dans macOS est perdu."
    ),
    "Power off": "Arrêter",
    "Starting %s…": "Démarrage de %s…",
    "%s started": "%s démarrée",
    "Stopping %s…": "Arrêt de %s…",
    "%s stopped": "%s arrêtée",
    "%s deleted": "%s supprimée",
    "Normal window": "Fenêtre normale",
    "Borderless fullscreen": "Plein écran sans bordures",
    "Settings of %s": "Paramètres de %s",
    "Resources": "Ressources",
    "CPU cores": "Cœurs de processeur",
    "Memory": "Mémoire",
    "in GB; this host has %d GB": "en Go ; cet ordinateur a %d Go",
    "Display": "Affichage",
    "Resolution": "Résolution",
    "the size the window opens at; the guest follows the window": (
        "la taille d'ouverture de la fenêtre ; l'invité suit la fenêtre"
    ),
    "Window mode": "Mode de fenêtre",
    "borderless fills the whole screen, with no title bar or borders (Ctrl+Alt+F leaves it)": (
        "sans bordures occupe tout l'écran, sans barre de titre ni bordures (Ctrl+Alt+F pour en sortir)"
    ),
    "macOS decides it: with no driver for VMware SVGA the guest keeps the size it boots with": (
        "c'est macOS qui décide : sans pilote pour VMware SVGA, l'invité garde la "
        "taille avec laquelle il démarre"
    ),
    "the guest keeps its own size, so fullscreen scales the picture and may leave black bars": (
        "l'invité garde sa propre taille, donc le plein écran met l'image à l'échelle "
        "et peut laisser des bandes noires"
    ),
    "Devices": "Périphériques",
    "Audio": "Audio",
    "Sound and microphone in the guest": "Son et microphone dans l'invité",
    "Network": "Réseau",
    "user-mode networking (NAT)": "réseau en mode utilisateur (NAT)",
    "Save": "Enregistrer",
    "Saved. They apply at the next start.": (
        "Enregistré. Applicable au prochain démarrage."
    ),
    "New virtual machine": "Nouvelle machine virtuelle",
    "macOS": "macOS",
    "Version": "Version",
    "the macOS that reims-ctl downloads from Apple and installs": (
        "le macOS que reims-ctl télécharge chez Apple et installe"
    ),
    "Offline installer": "Installateur hors ligne",
    "one whole release (13 to 20 GB) that installs without a network": (
        "une version complète (13 à 20 Go) qui s'installe sans réseau"
    ),
    "Name": "Nom",
    "letters, digits, - _ and . ; empty names it after the macOS version": (
        "lettres, chiffres, - _ et . ; vide la nomme d'après la version de macOS"
    ),
    "Disk size": "Taille du disque",
    "in GB; it only takes what the guest writes": (
        "en Go ; il n'occupe que ce que l'invité écrit"
    ),
    "Graphics": "Graphiques",
    "reims-vgpu on the host's Vulkan driver, accelerated": (
        "reims-vgpu sur le pilote Vulkan de l'ordinateur, accéléré"
    ),
    "QEMU's VMware SVGA: no acceleration on this computer, whose QEMU "
    "does not carry reims-vgpu's GPU device": (
        "VMware SVGA de QEMU : aucune accélération sur cet ordinateur, dont le QEMU "
        "n'inclut pas le périphérique GPU de reims-vgpu"
    ),
    "Start it once created": "La démarrer après création",
    "Create virtual machine": "Créer la machine virtuelle",
    "Creating %s…": "Création de %s…",
    "The installer is downloaded from Apple: this can take a while.": (
        "L'installateur est téléchargé chez Apple : cela peut prendre du temps."
    ),
    "Progress": "Progression",
    "Details": "Détails",
    "Back": "Retour",
    "Diagnosis": "Diagnostic",
    "System diagnosis": "Diagnostic du système",
    "Checks that this computer can run macOS with graphics acceleration: "
    "KVM, Vulkan, the GPU, udmabuf, QEMU and reims-util.": (
        "Vérifie que cet ordinateur peut exécuter macOS avec accélération graphique : "
        "KVM, Vulkan, le GPU, udmabuf, QEMU et reims-util."
    ),
    "Status": "État",
    "Diagnosis not run yet": "Diagnostic pas encore lancé",
    "Run diagnosis": "Lancer le diagnostic",
    "Running diagnosis…": "Diagnostic en cours…",
    "Everything is ready: this computer can run macOS VMs.": (
        "Tout est prêt : cet ordinateur peut exécuter des machines virtuelles macOS."
    ),
    "%d check failed.": "%d vérification a échoué.",
    "%d checks failed.": "%d vérifications ont échoué.",
    "The diagnosis reported problems.": "Le diagnostic a signalé des problèmes.",
    "Diagnosis finished": "Diagnostic terminé",
    "The diagnosis found problems": "Le diagnostic a trouvé des problèmes",
    "See details": "Voir les détails",
    "Output": "Résultat",
    "The built-in reims-ctl is missing": "Le reims-ctl intégré est absent",
    "reims-ctl and reims-util come inside this package, so nothing is "
    "downloaded at run time. If they do not appear, the installation is "
    "incomplete: reinstall MacOS from Pulsar Store.": (
        "reims-ctl et reims-util sont fournis dans ce paquet : rien n'est téléchargé "
        "à l'exécution. S'ils sont absents, l'installation est incomplète : "
        "réinstallez MacOS depuis Pulsar Store."
    ),
    "Search again": "Rechercher à nouveau",
    "reims-ctl found": "reims-ctl trouvé",
    "reims-ctl is not installed": "reims-ctl n'est pas installé",
    "bundled with the app (updated with Pulsar OS)": (
        "fourni avec l'application (mis à jour avec Pulsar OS)"
    ),
    "Name is required.": "Le nom est obligatoire.",
    "The name can only hold letters, digits, - _ and .": (
        "Le nom ne peut contenir que des lettres, des chiffres, - _ et ."
    ),
    "A VM with that name already exists.": "Une VM de ce nom existe déjà.",
    "VM created": "VM créée",
    "reims-ctl failed": "reims-ctl a échoué",
    "Close": "Fermer",
    "reims-util could not be queried; showing the versions reims-ctl knows.": (
        "reims-util n'a pas pu être interrogé ; versions connues de reims-ctl affichées."
    ),
    "Engine": "Moteur",
}

_IT = {
    'A newer reims engine is available': 'È disponibile un motore reims più recente',
    'The engine in use is out of date compared with the official reims-vgpu repository.': 'Il motore in uso è obsoleto rispetto al repository ufficiale di reims-vgpu.',
    'Update engine': 'Aggiorna il motore',
    'Updating the engine…': 'Aggiornamento del motore…',
    'Engine updated. New VM starts use it.': 'Motore aggiornato. Gli avvii successivi delle VM lo useranno.',
    'Engine update failed; the current engine was kept': 'Aggiornamento non riuscito; il motore attuale è stato mantenuto',
    'Updating needs git, cargo and patch (missing: %s)': "L'aggiornamento richiede git, cargo e patch (mancano: %s)",
    'Later': 'Più tardi',
    "MacOS": "MacOS",
    "Settings": "Impostazioni",
    "New VM": "Nuova VM",
    "Virtual machines": "Macchine virtuali",
    "started and configured through reims-ctl": (
        "avviate e configurate tramite reims-ctl"
    ),
    "Refresh": "Aggiorna",
    "No virtual machines yet": "Nessuna macchina virtuale",
    "Create a macOS virtual machine to get started.": (
        "Crea una macchina virtuale macOS per iniziare."
    ),
    "Create a virtual machine": "Crea una macchina virtuale",
    "running": "in esecuzione",
    "stopped": "arrestata",
    "broken": "danneggiata",
    "Start": "Avvia",
    "Stop": "Arresta",
    "More": "Altro",
    "QEMU log": "Registro di QEMU",
    "Serial console": "Console seriale",
    "QEMU command": "Comando QEMU",
    "Delete…": "Elimina…",
    "Delete “%s”?": "Eliminare «%s»?",
    "Its disk and settings are deleted too. This cannot be undone.": (
        "Vengono eliminati anche il disco e le impostazioni. L'operazione è irreversibile."
    ),
    "Delete": "Elimina",
    "Cancel": "Annulla",
    "Power off now": "Spegni subito",
    "Power off now?": "Spegnere subito?",
    "The guest is powered off at once, as if the cable were pulled. Unsaved "
    "work in macOS is lost.": (
        "Il sistema ospite viene spento subito, come staccando la corrente. "
        "Il lavoro non salvato in macOS va perso."
    ),
    "Power off": "Spegni",
    "Starting %s…": "Avvio di %s…",
    "%s started": "%s avviata",
    "Stopping %s…": "Arresto di %s…",
    "%s stopped": "%s arrestata",
    "%s deleted": "%s eliminata",
    "Normal window": "Finestra normale",
    "Borderless fullscreen": "Schermo intero senza bordi",
    "Settings of %s": "Impostazioni di %s",
    "Resources": "Risorse",
    "CPU cores": "Core CPU",
    "Memory": "Memoria",
    "in GB; this host has %d GB": "in GB; questo computer ha %d GB",
    "Display": "Schermo",
    "Resolution": "Risoluzione",
    "the size the window opens at; the guest follows the window": (
        "la dimensione con cui si apre la finestra; l'ospite segue la finestra"
    ),
    "Window mode": "Modalità finestra",
    "borderless fills the whole screen, with no title bar or borders (Ctrl+Alt+F leaves it)": (
        "senza bordi occupa tutto lo schermo, senza barra del titolo né bordi (Ctrl+Alt+F per uscirne)"
    ),
    "macOS decides it: with no driver for VMware SVGA the guest keeps the size it boots with": (
        "lo decide macOS: senza driver per VMware SVGA l'ospite mantiene la "
        "dimensione con cui si avvia"
    ),
    "the guest keeps its own size, so fullscreen scales the picture and may leave black bars": (
        "l'ospite mantiene la propria dimensione, quindi lo schermo intero scala "
        "l'immagine e può lasciare bande nere"
    ),
    "Devices": "Dispositivi",
    "Audio": "Audio",
    "Sound and microphone in the guest": "Audio e microfono nell'ospite",
    "Network": "Rete",
    "user-mode networking (NAT)": "rete in modalità utente (NAT)",
    "Save": "Salva",
    "Saved. They apply at the next start.": (
        "Salvato. Si applica al prossimo avvio."
    ),
    "New virtual machine": "Nuova macchina virtuale",
    "macOS": "macOS",
    "Version": "Versione",
    "the macOS that reims-ctl downloads from Apple and installs": (
        "il macOS che reims-ctl scarica da Apple e installa"
    ),
    "Offline installer": "Installatore offline",
    "one whole release (13 to 20 GB) that installs without a network": (
        "una versione completa (13-20 GB) che si installa senza rete"
    ),
    "Name": "Nome",
    "letters, digits, - _ and . ; empty names it after the macOS version": (
        "lettere, cifre, - _ e . ; vuoto la nomina dalla versione di macOS"
    ),
    "Disk size": "Dimensione disco",
    "in GB; it only takes what the guest writes": (
        "in GB; occupa solo ciò che scrive l'ospite"
    ),
    "Graphics": "Grafica",
    "reims-vgpu on the host's Vulkan driver, accelerated": (
        "reims-vgpu sul driver Vulkan del computer, accelerata"
    ),
    "QEMU's VMware SVGA: no acceleration on this computer, whose QEMU "
    "does not carry reims-vgpu's GPU device": (
        "VMware SVGA di QEMU: nessuna accelerazione su questo computer, il cui QEMU "
        "non include il dispositivo GPU di reims-vgpu"
    ),
    "Start it once created": "Avviarla appena creata",
    "Create virtual machine": "Crea macchina virtuale",
    "Creating %s…": "Creazione di %s…",
    "The installer is downloaded from Apple: this can take a while.": (
        "L'installatore viene scaricato da Apple: può richiedere tempo."
    ),
    "Progress": "Avanzamento",
    "Details": "Dettagli",
    "Back": "Indietro",
    "Diagnosis": "Diagnostica",
    "System diagnosis": "Diagnostica del sistema",
    "Checks that this computer can run macOS with graphics acceleration: "
    "KVM, Vulkan, the GPU, udmabuf, QEMU and reims-util.": (
        "Verifica che questo computer possa eseguire macOS con accelerazione grafica: "
        "KVM, Vulkan, la GPU, udmabuf, QEMU e reims-util."
    ),
    "Status": "Stato",
    "Diagnosis not run yet": "Diagnostica non ancora eseguita",
    "Run diagnosis": "Esegui diagnostica",
    "Running diagnosis…": "Diagnostica in corso…",
    "Everything is ready: this computer can run macOS VMs.": (
        "Tutto pronto: questo computer può eseguire macchine virtuali macOS."
    ),
    "%d check failed.": "%d controllo non riuscito.",
    "%d checks failed.": "%d controlli non riusciti.",
    "The diagnosis reported problems.": "La diagnostica ha segnalato problemi.",
    "Diagnosis finished": "Diagnostica completata",
    "The diagnosis found problems": "La diagnostica ha trovato problemi",
    "See details": "Vedi dettagli",
    "Output": "Risultato",
    "The built-in reims-ctl is missing": "Manca il reims-ctl incluso",
    "reims-ctl and reims-util come inside this package, so nothing is "
    "downloaded at run time. If they do not appear, the installation is "
    "incomplete: reinstall MacOS from Pulsar Store.": (
        "reims-ctl e reims-util sono inclusi in questo pacchetto, quindi non viene "
        "scaricato nulla all'avvio. Se mancano, l'installazione è incompleta: "
        "reinstalla MacOS da Pulsar Store."
    ),
    "Search again": "Cerca di nuovo",
    "reims-ctl found": "reims-ctl trovato",
    "reims-ctl is not installed": "reims-ctl non è installato",
    "bundled with the app (updated with Pulsar OS)": (
        "incluso con l'app (aggiornato con Pulsar OS)"
    ),
    "Name is required.": "Il nome è obbligatorio.",
    "The name can only hold letters, digits, - _ and .": (
        "Il nome può contenere solo lettere, cifre, - _ e ."
    ),
    "A VM with that name already exists.": "Esiste già una VM con questo nome.",
    "VM created": "VM creata",
    "reims-ctl failed": "reims-ctl ha fallito",
    "Close": "Chiudi",
    "reims-util could not be queried; showing the versions reims-ctl knows.": (
        "Impossibile interrogare reims-util; mostro le versioni note a reims-ctl."
    ),
    "Engine": "Motore",
}

_TRANSLATIONS = {"es": _ES, "fr": _FR, "it": _IT}


def language():
    return _LANGUAGE


def t(message):
    """Translate a message: English source text, the session's language as key."""
    table = _TRANSLATIONS.get(_LANGUAGE)
    if table:
        return table.get(message, message)
    return message


def format_size(memory_gb):
    return "%d GB" % memory_gb


def human_state(state):
    if state in ("running", "stopped", "broken"):
        return t(state)
    return state


_CSS = b"""
.macvm-mono {
  font-family: monospace;
  font-size: 0.92em;
}
.macvm-banner {
  padding: 8px 12px;
}
"""


def install_css():
    provider = Gtk.CssProvider()
    provider.load_from_data(_CSS)
    display = Gdk.Display.get_default()
    if display is not None:
        Gtk.StyleContext.add_provider_for_display(
            display, provider, Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION
        )


def make_text_view(wrap=True, monospace=True):
    view = Gtk.TextView()
    view.set_editable(False)
    view.set_cursor_visible(False)
    view.set_monospace(monospace)
    view.set_wrap_mode(Gtk.WrapMode.WORD_CHAR if wrap else Gtk.WrapMode.NONE)
    view.set_left_margin(10)
    view.set_right_margin(10)
    view.set_top_margin(8)
    view.set_bottom_margin(8)
    view.add_css_class("macvm-mono")
    buffer = view.get_buffer()
    buffer.create_tag("ok", foreground="#2ec27e")
    buffer.create_tag("fail", foreground="#e01b24", weight=700)
    return view


def set_text(view, text):
    view.get_buffer().set_text(text or "")


def append_line(view, line):
    buffer = view.get_buffer()
    end = buffer.get_end_iter()
    if buffer.get_char_count():
        buffer.insert(end, "\n")
        end = buffer.get_end_iter()
    buffer.insert(end, line)
    mark = buffer.create_mark(None, buffer.get_end_iter(), False)
    view.scroll_mark_onscreen(mark)


def run_async(function, on_done):
    """Run `function` in a thread and hand its result (or exception) to the UI."""

    def runner():
        try:
            result = function()
        except Exception as error:  # noqa: BLE001 - reported in the UI
            result = error

        def deliver():
            on_done(result)
            return False

        GLib.idle_add(deliver)

    threading.Thread(target=runner, daemon=True).start()


def run_stream(command, on_line, on_done):
    """Run a command streaming lines to `on_line`, then report to `on_done`."""
    import reims_backend as backend

    def emit(line):
        GLib.idle_add(_emit_line, on_line, line)

    def runner():
        try:
            status, output = backend.run_stream(command, emit)
        except Exception as error:  # noqa: BLE001
            status, output = -1, str(error)

        def deliver():
            on_done(status, output)
            return False

        GLib.idle_add(deliver)

    threading.Thread(target=runner, daemon=True).start()


def _emit_line(on_line, line):
    on_line(line)
    return False


def confirm(parent, heading, body, accept_label, on_accept):
    """Ask before a destructive action."""
    if hasattr(Adw, "AlertDialog"):
        dialog = Adw.AlertDialog(heading=heading, body=body)
        dialog.add_response("cancel", t("Cancel"))
        dialog.add_response("accept", accept_label)
        dialog.set_response_appearance("accept", Adw.ResponseAppearance.DESTRUCTIVE)
        dialog.set_default_response("cancel")
        dialog.set_close_response("cancel")

        def response(_dialog, response_id):
            if response_id == "accept":
                on_accept()

        dialog.connect("response", response)
        dialog.present(parent)
        return
    dialog = Adw.MessageDialog(transient_for=parent, modal=True, heading=heading, body=body)
    dialog.add_response("cancel", t("Cancel"))
    dialog.add_response("accept", accept_label)
    dialog.set_response_appearance("accept", Adw.ResponseAppearance.DESTRUCTIVE)
    dialog.set_default_response("cancel")

    def response(_dialog, response_id):
        if response_id == "accept":
            on_accept()

    dialog.connect("response", response)
    dialog.present()


def show_text_dialog(parent, title, text):
    """A read-only window with monospaced text (logs, QEMU command, ...)."""
    view = make_text_view(wrap=False)
    set_text(view, text)
    scroller = Gtk.ScrolledWindow()
    scroller.set_child(view)
    scroller.set_vexpand(True)
    scroller.set_hexpand(True)

    header = Adw.HeaderBar()
    header.set_title_widget(Gtk.Label(label=title))
    toolbar = Adw.ToolbarView()
    toolbar.add_top_bar(header)
    toolbar.set_content(scroller)

    if hasattr(Adw, "Dialog"):
        dialog = Adw.Dialog()
        dialog.set_title(title)
        dialog.set_content_width(760)
        dialog.set_content_height(540)
        dialog.set_child(toolbar)
        dialog.present(parent)
        return
    window = Gtk.Window(title=title)
    window.set_transient_for(parent)
    window.set_modal(True)
    window.set_default_size(760, 540)
    window.set_child(toolbar)
    window.present()
