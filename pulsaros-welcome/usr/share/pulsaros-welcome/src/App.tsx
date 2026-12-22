import { useState } from "react";
import { HelloPage } from "@/modules/hello";
import { FeaturesPage } from "@/modules/features";
import { ReleasePage } from "@/modules/release";
import { closeWindow, writeSentinel } from "@/modules/core/api";
import { SHOW_FEATURE_SLIDES } from "@/config";

type Screen = "hello" | "features" | "release";

function App() {
  const [screen, setScreen] = useState<Screen>("hello");

  const handleFinish = async () => {
    try {
      await writeSentinel();
    } catch {
      // ignore
    }
    try {
      await closeWindow();
    } catch {
      window.close();
    }
  };

  if (screen === "hello") {
    // The feature slideshow is kept but disabled; see src/config.ts.
    return <HelloPage onContinue={() => setScreen(SHOW_FEATURE_SLIDES ? "features" : "release")} />;
  }

  if (screen === "features") {
    return <FeaturesPage onBack={() => setScreen("hello")} onFinish={handleFinish} />;
  }

  return <ReleasePage onFinish={handleFinish} />;
}

export default App;
