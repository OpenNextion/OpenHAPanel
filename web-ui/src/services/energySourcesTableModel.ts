import type { EnergyData, EnergyMeter, EnergyType } from '@/types/energy';
import type { IHassEntityRegistryDisplayEntry, IHassStateEntry } from '@/types/haRegistry';
import { energyMeterName, sumEnergyChanges } from './energyModel';
import { getEnergyGasPrecision } from './energyDisplay';
import { energyUsagePalette, shadeEnergyUsageColor } from './energyUsageColor';
import { gridEnergyCost, sourceEnergyCost } from './energyCosts';

export const sourcesTablePalette = {
    ...energyUsagePalette,
    gas: { variable: '--screen-energy-gas-color', fallback: '#8e021b' },
    water: { variable: '--screen-tone-cyan-color', fallback: '#00bcd4' },
};
type ColorKind = keyof typeof sourcesTablePalette;
interface SourceColor { kind: ColorKind; colorIndex: number }
export interface EnergySourceTableRow extends SourceColor {
    key: string;
    label: string;
    suffix?: 'consumed' | 'exported' | 'charged' | 'discharged';
    value: number;
    unit: string;
    cost: number | null;
    displayPrecision?: number;
}
export interface EnergySourceTableGroup {
    type: EnergyType;
    rows: EnergySourceTableRow[];
    totals: (SourceColor & { value: number; unit: string; cost: number | null; displayPrecision?: number })[];
}

const totalKinds: Record<EnergyType, ColorKind> = { home: 'home', solar: 'solar', battery: 'batteryOut', grid: 'gridIn', gas: 'gas', water: 'water' };

export function buildEnergySourcesTable(data: EnergyData, types: readonly string[], states: ReadonlyMap<string, IHassStateEntry>, entities: readonly IHassEntityRegistryDisplayEntry[] = []): EnergySourceTableGroup[] {
    const meterName = (meter: EnergyMeter) => energyMeterName(meter, data, String(states.get(meter.id)?.attributes?.friendly_name ?? '') || undefined);
    return (['home', 'solar', 'battery', 'grid', 'gas', 'water'] as const).filter((type) => types.includes(type)).flatMap<EnergySourceTableGroup>((type) => {
        const sources = data.sources.map((source, group) => ({ source, group })).filter(({ source }) => source.type === type);
        if (!sources.length) return [];
        const rows: EnergySourceTableRow[] = [];
        let importIndex = 0, exportIndex = 0;
        sources.forEach(({ source, group }, colorIndex) => {
            const meters = data.meters.filter((meter) => meter.group === group && meter.type === type);
            const addRow = (key: string, selected: EnergyMeter[], kind: ColorKind, sign: number, index: number, label?: string, suffix?: EnergySourceTableRow['suffix']) => {
                if (!selected.length) return;
                const values = selected.map((meter) => sumEnergyChanges(data.statistics[meter.id])).filter((value): value is number => value !== null);
                const primary = selected[0];
                const cost = sourceEnergyCost(data, source, primary.id, sign);
                if (!values.length && !cost) return;
                rows.push({ key, label: label || meterName(primary), suffix,
                    value: values.reduce((sum, value) => sum + value, 0) * sign, unit: primary.unit, cost, kind, colorIndex: index,
                    ...(type === 'gas' ? { displayPrecision: getEnergyGasPrecision(selected, states, entities, primary.unit) } : {}),
                });
            };
            if (type === 'battery') {
                const discharge = meters.filter((meter) => ['batteryOut', 'batteryToHome', 'batteryToGrid'].includes(meter.role));
                const charge = meters.filter((meter) => ['batteryIn', 'gridToBattery', 'solarToBattery'].includes(meter.role));
                const directional = !meters.some((meter) => meter.role === 'batteryIn' || meter.role === 'batteryOut');
                const name = source.name || (directional && (charge[0] || discharge[0]) ? meterName(charge[0] || discharge[0]) : undefined);
                // HA lists the configured discharge statistic first, then charge.
                addRow(`${group}:discharge`, discharge, 'batteryOut', 1, colorIndex, name, name ? 'discharged' : undefined);
                addRow(`${group}:charge`, charge, 'batteryIn', -1, colorIndex, name, name ? 'charged' : undefined);
            } else if (type === 'grid') {
                const bidirectional = meters.some((meter) => meter.role === 'gridIn') && meters.some((meter) => meter.role === 'gridOut');
                for (const meter of meters) {
                    const returned = meter.role === 'gridOut';
                    const index = returned ? exportIndex++ : importIndex++;
                    addRow(`${group}:${meter.role}:${meter.id}`, [meter], returned ? 'gridOut' : 'gridIn', returned ? -1 : 1, index, source.name, source.name && bidirectional ? returned ? 'exported' : 'consumed' : undefined);
                }
            } else {
                for (const meter of meters) addRow(`${group}:${meter.role}:${meter.id}`, [meter], totalKinds[type], 1, colorIndex, type === 'home' ? source.name || data.homeName : source.name);
            }
        });
        if (type === 'home') return rows.length ? [{ type, rows, totals: [] }] : [];
        if (type === 'grid' && !rows.length) return [];
        const defaultUnit = type === 'gas' ? data.gasUnit ?? '' : type === 'water' ? data.waterUnit ?? '' : 'kWh';
        const units = rows.length ? [...new Set(rows.map((row) => row.unit))] : [defaultUnit];
        const totals = units.map((unit) => ({ unit, value: rows.filter((row) => row.unit === unit).reduce((sum, row) => sum + row.value, 0),
            cost: type === 'grid' ? gridEnergyCost(data) : rows.some((row) => row.unit === unit && row.cost !== null)
                ? rows.filter((row) => row.unit === unit).reduce((sum, row) => sum + (row.cost ?? 0), 0) : null,
            kind: totalKinds[type], colorIndex: 0,
            ...(type === 'gas' ? { displayPrecision: data.gasDisplayPrecision } : {}),
        }));
        return [{ type, rows, totals }];
    });
}

export const sourceTableColorKey = (row: SourceColor) => `${row.kind}:${row.colorIndex}`;
export const sourceTableColorVariable = (row: SourceColor) => `var(${sourcesTablePalette[row.kind].variable})`;

/** Reuse the usage graph's HA palette and Lab shading, including per-source overrides. */
export function resolveSourcesTableColors(styles: Pick<CSSStyleDeclaration, 'getPropertyValue'>, groups: EnergySourceTableGroup[], dark: boolean) {
    const colors: Record<string, string> = {};
    for (const group of groups) for (const row of [...group.rows, ...group.totals]) {
        const { variable, fallback } = sourcesTablePalette[row.kind];
        const indexed = styles.getPropertyValue(`${variable}-${row.colorIndex}`).trim();
        const base = styles.getPropertyValue(variable).trim() || fallback;
        colors[sourceTableColorKey(row)] = shadeEnergyUsageColor(indexed || base, indexed ? 0 : row.colorIndex, dark);
    }
    return colors;
}
