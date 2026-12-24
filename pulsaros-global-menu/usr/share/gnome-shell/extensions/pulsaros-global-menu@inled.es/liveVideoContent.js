// Shared by the desktop and lock-screen live wallpapers: a Clutter content that can be refilled with RGBA
// video frames. Clutter.Image no longer exists in current GNOME Shell; St.ImageContent replaces it (GNOME 48+
// takes the Cogl context as its first set_bytes argument).
import St from 'gi://St';
import Cogl from 'gi://Cogl';

export function newVideoContent(width, height) {
    return new St.ImageContent({preferred_width: width, preferred_height: height});
}

export function setVideoFrame(content, bytes, width, height) {
    const ctx = [];
    const backend = global.stage?.context?.get_backend?.();
    if (content.set_bytes.length === 6 && backend?.get_cogl_context)
        ctx.push(backend.get_cogl_context());
    content.set_bytes(...ctx, bytes, Cogl.PixelFormat.RGBA_8888, width, height, width * 4);
}
