// Keep geometry in CSS pixel coordinates for SVG paths and scale it to the
// device preview's 0.67 size. Svelte converts rendered dimensions to rem.
const screenSize = (pixels: number) => pixels * 0.67;

export const DISTRIBUTION_RADIUS = screenSize(40);

export interface DistributionNodeMetrics {
    diameter: number;
    radius: number;
    iconSize: number;
    valueFontSize: number;
    labelFontSize: number;
    labelWidth: number;
}

interface DistributionTopology {
    hasGrid: boolean;
    hasBranch: boolean;
    topRow: boolean;
    bottomRow: boolean;
    homeOnly?: boolean;
}

const SIZE_PRESETS = [
    { diameter: screenSize(80), padding: screenSize(16), minGap: screenSize(16), iconSize: screenSize(24), valueFontSize: screenSize(12), labelFontSize: screenSize(12) },
    { diameter: screenSize(64), padding: screenSize(8), minGap: screenSize(12), iconSize: screenSize(20), valueFontSize: screenSize(11), labelFontSize: screenSize(11) },
    { diameter: screenSize(48), padding: screenSize(4), minGap: screenSize(8), iconSize: screenSize(16), valueFontSize: screenSize(8), labelFontSize: screenSize(10) },
] as const;

/** Keep nodes at discrete readable sizes; only the space between columns is fluid. */
export function createEnergyDistributionLayout(topology: DistributionTopology, availableWidth?: number) {
    const columns = 1 + Number(topology.hasGrid) + Number(topology.hasBranch);
    const measuredWidth = typeof availableWidth === 'number' && Number.isFinite(availableWidth) && availableWidth > 0
        ? availableWidth : undefined;
    const minimumWidth = (size: typeof SIZE_PRESETS[number]) => 2 * size.padding + columns * size.diameter + (columns - 1) * size.minGap;
    const preset = SIZE_PRESETS.find((size) => measuredWidth === undefined || measuredWidth >= minimumWidth(size)) ?? SIZE_PRESETS[SIZE_PRESETS.length - 1];
    // A container narrower than the last preset scrolls instead of shrinking the nodes.
    const width = Math.max(minimumWidth(preset), measuredWidth ?? screenSize(112 + (columns - 1) * 176));
    const radius = preset.diameter / 2;
    const step = columns > 1 ? (width - 2 * preset.padding - preset.diameter) / (columns - 1) : 0;
    const firstX = columns > 1 ? preset.padding + radius : width / 2;
    const rowStep = preset.diameter + screenSize(32);
    const topY = topology.homeOnly ? radius + preset.padding : radius + preset.labelFontSize + screenSize(20);
    const middleY = topY + (topology.topRow ? rowStep : 0);
    const bottomY = middleY + rowStep;
    const node: DistributionNodeMetrics = {
        diameter: preset.diameter, radius, iconSize: preset.iconSize,
        valueFontSize: preset.valueFontSize, labelFontSize: preset.labelFontSize,
        labelWidth: topology.homeOnly ? preset.diameter : Math.min(preset.diameter + screenSize(32), columns > 1 ? step - screenSize(4) : width - screenSize(8), 2 * firstX),
    };
    return {
        node, width, height: topology.homeOnly
            ? topY + radius + preset.labelFontSize + screenSize(8) + preset.padding
            : (topology.bottomRow ? bottomY : middleY) + radius + preset.labelFontSize + screenSize(16),
        gridX: firstX,
        branchX: firstX + (topology.hasGrid ? step : 0),
        homeX: topology.homeOnly ? width - preset.padding - radius : firstX + (columns - 1) * step,
        topY, middleY, bottomY,
    };
}
