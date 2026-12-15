import type { THassStatisticsType } from '@/types/statistics';

/** Keep range limits around the mean for bars and legends without mutating configuration. */
export function orderStatisticsTypes(types: readonly THassStatisticsType[]) {
    const priority = (type: THassStatisticsType) => type === 'min' ? -1 : type === 'max' ? 1 : 0;
    return [...types].sort((left, right) => priority(left) - priority(right));
}

/** HA uses alpha variants of the entity color, rather than a color per stat type. */
export function getStatisticsBarAppearance(
    type: THassStatisticsType,
    availableTypes: readonly THassStatisticsType[],
    selectedTypes: readonly THassStatisticsType[] = availableTypes,
) {
    const hasMean = availableTypes.includes('mean');
    const hasMin = availableTypes.includes('min');
    const hasMax = availableTypes.includes('max');
    const drawBands = [hasMean, hasMin, hasMax].filter(Boolean).length > 1;
    const bandTop = hasMax ? 'max' : 'mean';
    const bandBottom = hasMin ? 'min' : 'mean';
    const band = drawBands && (type === bandTop || type === bandBottom);
    const mutedBorder = (band && hasMean && hasMin && hasMax)
        || (selectedTypes.includes('state') && (type === 'sum' || type === 'change'));

    return { fillOpacity: (band ? 63 : 127) / 255, strokeOpacity: mutedBorder ? 127 / 255 : 1 };
}
