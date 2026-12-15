import type { TStatisticEntityConfig } from '@/types/screenConfig';

// HA Core 2026.12.0 / frontend 20261125.4: resources/theme/color/color.globals.ts.
// These fallbacks belong only to statistics charts; no application colors change.
const PALETTE = [
    '#4269d0', '#f4bd4a', '#ff725c', '#6cc5b0', '#a463f2', '#ff8ab7',
    '#9c6b4e', '#97bbf5', '#01ab63', '#094bad', '#c99000', '#d84f3e',
    '#49a28f', '#048732', '#d96895', '#8043ce', '#7599d1', '#7a4c31',
    '#6989f4', '#ffd444', '#ff957c', '#8fe9d3', '#62cc71', '#ffadda',
    '#c884ff', '#badeff', '#bf8b6d', '#927acc', '#97ee3f', '#bf3947',
    '#9f5b00', '#f48758', '#8caed6', '#f2b94f', '#eff26e', '#e43872',
    '#d9b100', '#9d7a00', '#698cff', '#00d27e', '#d06800', '#009f82',
    '#c49200', '#cbe8ff', '#fecddf', '#c27eb6', '#8cd2ce', '#c4b8d9',
    '#f883b0', '#a49100', '#f48800', '#27d0df', '#a04a9b', '#4269d0',
] as const;

const LEGACY_COLOR_OPTIONS: Record<string, string> = {
    primary: 'var(--primary-button-bg)', warning: 'var(--bs-warning)',
    danger: 'var(--bs-danger)', info: 'var(--bs-info)', success: 'var(--bs-success)',
};

/** Explicit colors do not consume a position in HA's automatic graph palette. */
export function getStatisticsSeriesColors(entities: readonly TStatisticEntityConfig[]): string[] {
    let colorIndex = 0;
    return entities.map((entity) => {
        const color = typeof entity === 'object' ? entity.color?.trim() : undefined;
        if (color) return Object.prototype.hasOwnProperty.call(LEGACY_COLOR_OPTIONS, color) ? LEGACY_COLOR_OPTIONS[color] : color;
        const index = colorIndex++;
        const fallbackIndex = index % PALETTE.length;
        return `var(--graph-color-${index + 1}, var(--color-${fallbackIndex + 1}, ${PALETTE[fallbackIndex]}))`;
    });
}
