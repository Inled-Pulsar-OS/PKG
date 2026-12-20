import { t } from "@/modules/i18n";
interface WifiNotNetworkProps {
  scan: () => void;
}

export function WifiNotNetwork({ scan }: WifiNotNetworkProps) {
  return (
    <div className="py-10 text-center">
      <p className="text-sm text-text-secondary">{t("No networks found.")}</p>
      <button
        onClick={scan}
        className="mt-3 text-sm font-medium text-accent hover:underline"
      >
        {t("Scan again")}
      </button>
    </div>
  );
}
