interface TimeTick { time: number; label: string; major: boolean }
interface AxisLayoutOptions {
    width: number;
    height: number;
    viewWidth: number;
    viewHeight: number;
    top: number;
    bottom: number;
    right: number;
    fontSize: number;
    labels: string[];
    measure: (label: string, fontSize: number) => number;
}

/** Reserve CSS-pixel space for HTML text, then convert back to SVG coordinates. */
export function getEnergyUsageAxisLayout(options: AxisLayoutOptions) {
    const { viewWidth, viewHeight, fontSize, measure } = options;
    const width = Math.max(1, options.width), height = Math.max(1, options.height);
    const scaleX = width / viewWidth, scaleY = height / viewHeight;
    const left = Math.max(0, ...options.labels.map((label) => measure(label, fontSize))) + 6;
    const right = Math.max(left + 1, width - Math.max(2, options.right * scaleX));
    const top = Math.max(options.top * scaleY, fontSize + 4);
    const bottom = Math.max(top + 1, height - Math.max((viewHeight - options.bottom) * scaleY, fontSize + 8));
    return {
        left: left / scaleX, right: right / scaleX,
        top: top / scaleY, bottom: bottom / scaleY,
        labelGapX: 4 / scaleX, labelGapY: 5 / scaleY,
        unitY: (top - 3) / scaleY,
        pixelWidth: width,
    };
}

/** Preserve time ticks and the first label's left alignment without clipping text. */
export function getEnergyUsageTimeLabels(ticks: TimeTick[], x: (time: number) => number, viewWidth: number, pixelWidth: number, fontSize: number, measure: AxisLayoutOptions['measure']) {
    const positions = ticks.map((tick) => x(tick.time) / viewWidth * pixelWidth);
    const widths = ticks.map((tick) => measure(tick.label, fontSize));
    let scale = 1;
    for (let index = 1; index < ticks.length; index++) {
        const needed = widths[index - 1] * (index === 1 ? 1 : 0.5) + widths[index] / 2;
        if (needed > 0) scale = Math.min(scale, Math.max(0, positions[index] - positions[index - 1] - 3) / needed);
    }
    const fittedSize = Math.max(1, Math.floor(fontSize * scale * 100) / 100);
    return {
        fontSize: fittedSize,
        labels: ticks.map((tick, index) => {
            const width = measure(tick.label, fittedSize);
            const position = index === 0
                ? Math.max(0, Math.min(pixelWidth - width, positions[index]))
                : Math.max(width / 2, Math.min(pixelWidth - width / 2, positions[index]));
            return { ...tick, position: position / pixelWidth * 100, first: index === 0 };
        }),
    };
}
