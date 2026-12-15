import type { EnergyUsageKind } from './energyUsageModel';

export const energyUsagePalette: Record<EnergyUsageKind, { variable: string; fallback: string }> = {
    gridIn: { variable: '--screen-energy-grid-consumption-color', fallback: '#488fc2' },
    gridOut: { variable: '--screen-energy-grid-return-color', fallback: '#8353d1' },
    solar: { variable: '--screen-tone-ha-orange-color', fallback: '#ff9800' },
    batteryIn: { variable: '--screen-energy-battery-in-color', fallback: '#f06292' },
    batteryOut: { variable: '--screen-energy-battery-out-color', fallback: '#4db6ac' },
    home: { variable: '--screen-tone-ha-sensor-badge-color', fallback: '#009ac7' },
};

/** HA varies sources of the same category in Lab lightness, by screen theme. */
export function shadeEnergyUsageColor(color: string, index: number, dark: boolean) {
    if (!index) return color;
    const hex = color.trim().replace(/^#/, '');
    const channels = /^[\da-f]{3}$/i.test(hex) ? [...hex].map((value) => parseInt(value + value, 16))
        : /^[\da-f]{6}$/i.test(hex) ? [0, 2, 4].map((offset) => parseInt(hex.slice(offset, offset + 2), 16))
        : color.match(/[\d.]+/g)?.slice(0, 3).map(Number);
    if (!channels || channels.length !== 3 || channels.some((value) => !Number.isFinite(value))) return color;
    const [r, g, b] = channels.map((channel) => {
        const value = channel / 255;
        return value <= 0.04045 ? value / 12.92 : ((value + 0.055) / 1.055) ** 2.4;
    });
    const transform = (value: number) => value > 216 / 24389 ? Math.cbrt(value) : (24389 / 27 * value + 16) / 116;
    const x = transform((0.4124564 * r + 0.3575761 * g + 0.1804375 * b) / 0.95047);
    const y = transform(0.2126729 * r + 0.7151522 * g + 0.0721750 * b);
    const z = transform((0.0193339 * r + 0.1191920 * g + 0.9503041 * b) / 1.08883);
    const shiftedY = (116 * y + (dark ? 18 : -18) * index) / 116;
    const inverse = (value: number) => value ** 3 > 216 / 24389 ? value ** 3 : (116 * value - 16) / (24389 / 27);
    const X = inverse(shiftedY + x - y) * 0.95047;
    const Y = inverse(shiftedY);
    const Z = inverse(shiftedY - y + z) * 1.08883;
    const linear = [3.2404542 * X - 1.5371385 * Y - 0.4985314 * Z, -0.9692660 * X + 1.8760108 * Y + 0.0415560 * Z, 0.0556434 * X - 0.2040259 * Y + 1.0572252 * Z];
    return '#' + linear.map((value) => {
        const encoded = value <= 0.0031308 ? 12.92 * value : 1.055 * value ** (1 / 2.4) - 0.055;
        return Math.round(Math.max(0, Math.min(1, encoded)) * 255).toString(16).padStart(2, '0');
    }).join('');
}
