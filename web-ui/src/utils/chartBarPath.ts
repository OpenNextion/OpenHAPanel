/** A bar with independently rounded value/baseline ends, in SVG coordinates. */
export function createChartBarPath(x: number, top: number, width: number, height: number, roundTop: boolean, roundBottom: boolean, maxRadius = 4, maxRadiusY = maxRadius) {
    const scale = maxRadius > 0 && maxRadiusY > 0 ? Math.max(0, Math.min(1, width / (2 * maxRadius), height / (2 * maxRadiusY))) : 0;
    const radiusX = maxRadius * scale, radiusY = maxRadiusY * scale;
    const upperX = roundTop ? radiusX : 0, upperY = roundTop ? radiusY : 0;
    const lowerX = roundBottom ? radiusX : 0, lowerY = roundBottom ? radiusY : 0;
    const right = x + width, bottom = top + height;
    return `M${x + upperX},${top}H${right - upperX}Q${right},${top} ${right},${top + upperY}V${bottom - lowerY}Q${right},${bottom} ${right - lowerX},${bottom}H${x + lowerX}Q${x},${bottom} ${x},${bottom - lowerY}V${top + upperY}Q${x},${top} ${x + upperX},${top}Z`;
}

/** Inner outer edges; shared stack edges overlap so the later color covers them. */
export function createChartBarShape(
    bounds: { x: number; y: number; width: number; height: number },
    roundTop: boolean,
    roundBottom: boolean,
    scaleX: number,
    scaleY = scaleX,
    joinedEdges: { top?: boolean; bottom?: boolean } = {},
) {
    const { x, y, width, height } = bounds;
    const widthPixels = width / scaleX, heightPixels = height / scaleY;
    const strokeWidth = Math.min(1.5, widthPixels, heightPixels);
    const insetX = strokeWidth / 2 * scaleX, insetY = strokeWidth / 2 * scaleY;
    const topInset = joinedEdges.top ? 0 : insetY;
    const bottomInset = joinedEdges.bottom ? 0 : insetY;
    const radius = Math.max(0, Math.min(4, widthPixels / 2, heightPixels / 2) - strokeWidth / 2);
    const path = createChartBarPath(
        x + insetX, y + topInset, Math.max(0, width - 2 * insetX), Math.max(0, height - topInset - bottomInset),
        roundTop, roundBottom, radius * scaleX, radius * scaleY,
    );
    return { path, strokeWidth };
}
