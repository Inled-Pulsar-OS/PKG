#!/bin/bash
# English: Homebrew on PATH for zsh login shells (never installed by pulsaros-essential; see pulsaros-brew-setup).
# Español: Homebrew en el PATH para shells de login zsh (pulsaros-essential no lo instala; ver pulsaros-brew-setup).
if [ -d /home/linuxbrew/.linuxbrew/bin ]; then
    case ":$PATH:" in
        *:/home/linuxbrew/.linuxbrew/bin:*) ;;
        *) PATH="/home/linuxbrew/.linuxbrew/bin:$PATH" ;;
    esac
fi
export PATH
# Homebrew never updates, installs hints or sends analytics on its own.
export HOMEBREW_NO_AUTO_UPDATE=1
export HOMEBREW_NO_ANALYTICS=1
export HOMEBREW_NO_ENV_HINTS=1
