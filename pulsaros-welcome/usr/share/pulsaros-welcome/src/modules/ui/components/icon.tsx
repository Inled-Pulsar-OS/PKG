import { cn } from "../utils/cn";
import { CheckCircle, Clock, Disk, Globe, Refresh, X } from "./ionicons";

const icons = {
  clock: Clock,
  refresh: Refresh,
  globe: Globe,
  disk: Disk,
  check: CheckCircle,
  x: X,
} as const;

export type IconName = keyof typeof icons;

interface IconProps {
  name: IconName;
  className?: string;
}

export function Icon({ name, className }: IconProps) {
  const Glyph = icons[name];
  return <Glyph size="1em" className={cn("inline-block align-middle", className)} />;
}

