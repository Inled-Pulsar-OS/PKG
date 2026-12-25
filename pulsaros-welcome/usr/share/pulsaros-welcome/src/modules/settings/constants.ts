import {
  Wifi,
  MonitorCog,
  Bluetooth,
  Cpu,
  Palette,
  ShoppingBag,
} from "@/modules/ui/components/ionicons";

import type { IonIcon } from "@/modules/ui/components/ionicons";
import { N_ } from "@/modules/i18n";

export interface SettingsCard {
  id: string;
  title: string;
  description: string;
  icon: IonIcon;
  action:
    | "wifi"
    | "driverman"
    | "display"
    | "bluetooth"
    | "software"
    | "appearance"
    | "optimizer";
}

export const SETTINGS_CARDS: SettingsCard[] = [
  {
    id: "software",
    title: N_("AppInstall"),
    description: N_("Unified App Center for apps, packages & extensions."),
    icon: ShoppingBag,
    action: "software",
  },
  {
    id: "driverman",
    title: N_("Driver Manager"),
    description: N_("Install, switch or remove GPU drivers."),
    icon: Cpu,
    action: "driverman",
  },
  {
    id: "display",
    title: N_("Display"),
    description: N_("Resolution, scaling and monitors."),
    icon: MonitorCog,
    action: "display",
  },
  {
    id: "appearance",
    title: N_("Appearance"),
    description: N_("Wallpapers, themes and accent colors."),
    icon: Palette,
    action: "appearance",
  },
  {
    id: "wifi",
    title: N_("Wi-Fi"),
    description: N_("Connect to networks and manage connections."),
    icon: Wifi,
    action: "wifi",
  },
  {
    id: "bluetooth",
    title: N_("Bluetooth"),
    description: N_("Pair headphones, keyboards and mice."),
    icon: Bluetooth,
    action: "bluetooth",
  },
];