import { useEffect, useRef } from "react";
import { t } from "@/modules/i18n";
import { mountSmoke } from "../smoke";
import "../release.css";

interface ReleasePageProps {
  onFinish: () => void;
}

/** Last screen of the welcome: the Pulsar OS 2.0 numerals over drifting vapour and a single button. */
export function ReleasePage({ onFinish }: ReleasePageProps) {
  const canvasRef = useRef<HTMLCanvasElement>(null);

  useEffect(() => {
    const canvas = canvasRef.current;
    if (!canvas) return;
    const reduceMotion = window.matchMedia("(prefers-reduced-motion: reduce)").matches;
    const dispose = mountSmoke(canvas, { still: reduceMotion, intensity: 0.85 });
    if (!dispose) canvas.style.display = "none";
    return () => dispose?.();
  }, []);

  useEffect(() => {
    const onKey = (e: KeyboardEvent) => {
      if (e.key === "Enter") onFinish();
    };
    window.addEventListener("keydown", onKey);
    return () => window.removeEventListener("keydown", onKey);
  }, [onFinish]);

  return (
    <div className="release">
      <canvas ref={canvasRef} className="release__smoke" aria-hidden="true" />
      <div className="release__inner">
        <p className="release__eyebrow release__rise release__rise--1">Pulsar OS</p>
        <h1 className="release__mega release__rise release__rise--2" aria-label="Pulsar OS 2.0">
          2.0
        </h1>
        <button className="release__button release__rise release__rise--3" onClick={onFinish}>
          {t("Enjoy it")}
        </button>
      </div>
    </div>
  );
}
