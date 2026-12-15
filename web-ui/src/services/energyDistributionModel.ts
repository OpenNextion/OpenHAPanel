import type { EnergyData, EnergyType } from '@/types/energy';
import type { IHassStateEntry } from '@/types/haRegistry';
import { getDistributionBattery, getDistributionCarbon } from './energyDisplay';
import { sumEnergyChanges, totalEnergyFlow } from './energyModel';
import { createEnergyDistributionLayout, DISTRIBUTION_RADIUS } from './energyDistributionLayout';

export { DISTRIBUTION_RADIUS };
const ENERGY_UNITS = ['Wh', 'kWh', 'MWh', 'GWh', 'TWh'];

export const distributionColors = {
    grid: 'var(--screen-tone-blue-color)',
    returned: 'var(--screen-tone-ha-cover-color)',
    solar: 'var(--screen-tone-ha-orange-color)',
    battery: 'var(--screen-tone-cyan-color)',
    charge: 'var(--bs-pink, var(--screen-tone-danger-color))',
    gas: 'var(--bs-danger)',
    water: 'var(--screen-tone-cyan-color)',
    other: 'var(--screen-tone-neutral-color)',
    neutral: 'var(--screen-text-primary)',
    lowCarbon: 'var(--screen-tone-positive-color)',
} as const;

export interface DistributionValue {
    value: number | null;
    unit: string;
    /** Display unit selected for all electrical nodes; the source value stays unchanged. */
    targetUnit?: string;
    color?: string;
    arrow?: 'left' | 'right' | 'up' | 'down';
    displayPrecision?: number;
}

export type DistributionNodeType = EnergyType | 'lowCarbon';
export interface DistributionNode {
    type: DistributionNodeType;
    x: number;
    y: number;
    icon: string;
    iconColor?: string;
    soc?: number;
    color: string;
    labelPosition: 'above' | 'below' | 'hidden';
    values: DistributionValue[];
}

export interface DistributionArc {
    type: string;
    fraction: number;
    offset: number;
    color: string;
}

interface Point { x: number; y: number }
export interface DistributionFlow {
    id: string;
    from: DistributionNodeType;
    to: DistributionNodeType;
    start: Point;
    end: Point;
    path: string;
    color: string;
    dots: { color: string; duration: number; reverse: boolean }[];
}

function getDistributionEnergyUnit(value: number, unit: string) {
    let index = ENERGY_UNITS.indexOf(unit);
    if (index < 0) return unit;
    let magnitude = Math.abs(value);
    while (magnitude < 1 && index > 0) { magnitude *= 1000; index--; }
    while (magnitude >= 1000 && index < ENERGY_UNITS.length - 1) { magnitude /= 1000; index++; }
    return ENERGY_UNITS[index];
}

/** Electrical nodes share a target unit; utilities retain their own unit selection. */
export function formatDistributionValue(value: number | null, unit: string, locale?: string, targetUnit?: string, displayPrecision?: number) {
    if (value === null || !Number.isFinite(value)) return '—';
    const originalUnit = unit;
    let amount = Math.abs(value) < 1e-9 ? 0 : value;
    const sourceIndex = ENERGY_UNITS.indexOf(unit);
    if (sourceIndex >= 0) {
        const pickedUnit = targetUnit && ENERGY_UNITS.includes(targetUnit) ? targetUnit : getDistributionEnergyUnit(amount, unit);
        amount *= 1000 ** (sourceIndex - ENERGY_UNITS.indexOf(pickedUnit));
        unit = pickedUnit;
    }
    const precision = unit === originalUnit ? displayPrecision : undefined;
    const digits = precision ?? (Math.abs(amount) < 10 ? 2 : Math.abs(amount) < 100 ? 1 : 0);
    return `${new Intl.NumberFormat(locale, { minimumFractionDigits: precision, maximumFractionDigits: digits }).format(amount)} ${unit}`.trim();
}

export function createDistributionArcs(parts: { type: string; value: number; color: string }[]): DistributionArc[] {
    const positive = parts.filter((part) => Number.isFinite(part.value) && part.value > 0);
    const sum = positive.reduce((total, part) => total + part.value, 0);
    let offset = 0;
    return positive.map((part) => {
        const fraction = part.value / sum;
        const arc = { type: part.type, color: part.color, fraction, offset };
        offset += fraction;
        return arc;
    });
}

// Every endpoint is on its node's circumference, including parallel flow lanes.
function port(node: DistributionNode, side: 'left' | 'right' | 'top' | 'bottom', lane: number, radius: number): Point {
    const reach = Math.sqrt(radius ** 2 - lane ** 2);
    return side === 'left' || side === 'right'
        ? { x: node.x + (side === 'left' ? -reach : reach), y: node.y + lane }
        : { x: node.x + lane, y: node.y + (side === 'top' ? -reach : reach) };
}

function pathBetween(start: Point, end: Point) {
    if (start.x === end.x || start.y === end.y) return `M${start.x} ${start.y}L${end.x} ${end.y}`;
    return `M${start.x} ${start.y}C${start.x} ${end.y} ${start.x} ${end.y} ${end.x} ${end.y}`;
}

/** Configuration determines topology; statistics only determine values and motion. */
export function createEnergyDistributionModel(data: EnergyData, availableWidth?: number, states: ReadonlyMap<string, IHassStateEntry> = new Map()) {
    const types = new Set(data.sources.map((source) => source.type));
    const total = totalEnergyFlow(data);
    const hasGrid = types.has('grid'), hasSolar = types.has('solar'), hasBattery = types.has('battery');
    const carbon = hasGrid ? getDistributionCarbon(data, total.gridIn, total.usedGrid) : undefined;
    const battery = getDistributionBattery(data, states);
    const maxEnergy = Math.max(carbon?.lowCarbon ?? 0, total.solar, total.gridIn, total.gridOut, total.usedTotal, total.batteryIn, total.batteryOut);
    const energyUnit = getDistributionEnergyUnit(maxEnergy, 'kWh');
    const hasGas = types.has('gas'), hasWater = types.has('water');
    const hasBranch = hasSolar || hasBattery;
    const topRow = Boolean(carbon) || hasSolar || hasGas || hasWater;
    const bottomRow = hasBattery || (hasGas && hasWater);
    const layout = createEnergyDistributionLayout({ hasGrid, hasBranch, topRow, bottomRow, homeOnly: !data.configured && types.size === 0 }, availableWidth);
    const { gridX, branchX, homeX, topY, middleY, bottomY } = layout;
    const nodes: DistributionNode[] = [];
    const electric = (value: number, color?: string, arrow?: DistributionValue['arrow']): DistributionValue => ({ value, unit: 'kWh', targetUnit: energyUnit, color, arrow });
    const add = (type: DistributionNodeType, x: number, y: number, icon: string, color: string, labelPosition: DistributionNode['labelPosition'], values: DistributionValue[], extras?: Pick<DistributionNode, 'soc' | 'iconColor'>) => {
        nodes.push({ type, x, y, icon, color, labelPosition, values, ...extras });
    };
    if (hasGrid) {
        const hasImport = data.meters.some((meter) => meter.role === 'gridIn');
        const hasExport = data.meters.some((meter) => meter.role === 'gridOut');
        add('grid', gridX, middleY, 'mdi:transmission-tower', distributionColors.grid, 'below', [
            ...(hasExport ? [electric(total.gridOut, distributionColors.returned, 'left')] : []),
            ...(hasImport ? [electric(total.gridIn, distributionColors.grid, hasExport ? 'right' : undefined)] : []),
        ]);
    }
    if (carbon) add('lowCarbon', gridX, topY, 'mdi:leaf', distributionColors.lowCarbon, 'above', [electric(carbon.lowCarbon)], { iconColor: distributionColors.lowCarbon });
    if (hasSolar) add('solar', branchX, topY, 'mdi:solar-power', distributionColors.solar, 'above', [electric(total.solar)]);
    if (hasBattery) add('battery', branchX, bottomY, battery.icon, distributionColors.battery, 'below', [electric(total.batteryIn, distributionColors.charge, 'down'), electric(total.batteryOut, distributionColors.battery, 'up')], { soc: battery.soc });
    add('home', homeX, middleY, 'mdi:home', data.configured ? distributionColors.grid : distributionColors.water, data.configured ? 'hidden' : 'below', [electric(total.usedTotal)]);
    for (const type of ['gas', 'water'] as const) {
        if (!types.has(type)) continue;
        const meters = data.meters.filter((meter) => meter.type === type);
        const values = [...new Set(meters.map((meter) => meter.unit))].map((unit) => {
            const amounts = meters.filter((meter) => meter.unit === unit).map((meter) => sumEnergyChanges(data.statistics[meter.id])).filter((amount): amount is number => amount !== null);
            return { unit, value: amounts.reduce((sum, amount) => sum + amount, 0), ...(type === 'gas' ? { displayPrecision: data.gasDisplayPrecision } : {}) };
        });
        const below = type === 'water' && hasGas;
        add(type, homeX, below ? bottomY : topY, type === 'gas' ? 'mdi:fire' : 'mdi:water', distributionColors[type], below ? 'below' : 'above', values.length ? values : [{ value: 0, unit: (type === 'gas' ? data.gasUnit : data.waterUnit) ?? '' }]);
    }

    const arcs = createDistributionArcs([
        { type: 'solar', value: total.usedSolar, color: distributionColors.solar },
        { type: 'battery', value: total.usedBattery, color: distributionColors.battery },
        { type: 'lowCarbon', value: carbon?.usedLowCarbon ?? 0, color: distributionColors.lowCarbon },
        { type: 'grid', value: total.usedGrid - (carbon?.usedLowCarbon ?? 0), color: distributionColors.grid },
        { type: 'other', value: total.usedOther, color: distributionColors.other },
    ]);
    const byType = new Map(nodes.map((node) => [node.type, node]));
    const flows: DistributionFlow[] = [];
    const flowSum = total.usedGrid + total.usedSolar + total.usedBattery + total.solarToGrid + total.solarToBattery + total.gridToBattery + total.batteryToGrid;
    const screenUnit = layout.node.radius / 40;
    const flow = (id: string, from: DistributionNodeType, to: DistributionNodeType, fromSide: Parameters<typeof port>[1], toSide: Parameters<typeof port>[1], fromLane: number, toLane: number, color: string, amounts: { value: number; color: string; reverse?: boolean }[]) => {
        const source = byType.get(from), target = byType.get(to);
        if (!source || !target) return;
        const start = port(source, fromSide, fromLane, layout.node.radius), end = port(target, toSide, toLane, layout.node.radius);
        flows.push({ id, from, to, start, end, path: pathBetween(start, end), color, dots: amounts.filter((amount) => Number.isFinite(amount.value) && Math.round(amount.value * 1000) > 0).map((amount) => ({ color: amount.color, reverse: Boolean(amount.reverse), duration: 6 - Math.min(1, amount.value / (flowSum || amount.value)) * 5 })) });
    };
    const remainingExport = Math.max(0, total.gridOut - total.solarToGrid - total.batteryToGrid);
    flow('low-carbon-grid', 'lowCarbon', 'grid', 'bottom', 'top', 0, 0, distributionColors.lowCarbon, []);
    flow('grid-home', 'grid', 'home', 'right', 'left', 0, 0, distributionColors.grid, [{ value: total.usedGrid, color: distributionColors.grid }, { value: remainingExport, color: distributionColors.returned, reverse: true }]);
    flow('solar-home', 'solar', 'home', 'bottom', 'left', (hasBattery ? 14 : 6) * screenUnit, -14 * screenUnit, distributionColors.solar, [{ value: total.usedSolar, color: distributionColors.solar }]);
    if (data.meters.some((meter) => meter.role === 'gridOut')) flow('solar-grid', 'solar', 'grid', 'bottom', 'right', (hasBattery ? -14 : -6) * screenUnit, -14 * screenUnit, distributionColors.returned, [{ value: total.solarToGrid, color: distributionColors.returned }]);
    flow('solar-battery', 'solar', 'battery', 'bottom', 'top', 0, 0, distributionColors.charge, [{ value: total.solarToBattery, color: distributionColors.charge }]);
    flow('battery-home', 'battery', 'home', 'top', 'left', 14 * screenUnit, 14 * screenUnit, distributionColors.battery, [{ value: total.usedBattery, color: distributionColors.battery }]);
    flow('battery-grid', 'battery', 'grid', 'top', 'right', -14 * screenUnit, 14 * screenUnit, total.gridToBattery > 0 ? distributionColors.neutral : distributionColors.battery, [{ value: total.gridToBattery, color: distributionColors.neutral, reverse: true }, { value: total.batteryToGrid, color: distributionColors.battery }]);
    for (const type of ['gas', 'water'] as const) {
        const node = byType.get(type);
        if (!node) continue;
        const below = node.y > middleY;
        const active = node.values.some((value) => value.value !== null && value.value > 0);
        flow(`${type}-home`, type, 'home', below ? 'top' : 'bottom', below ? 'bottom' : 'top', 0, 0, distributionColors[type], [{ value: active ? 1 : 0, color: distributionColors[type] }]);
        const edge = flows[flows.length - 1];
        for (const dot of edge.dots) dot.duration = 2;
    }
    return { nodes, flows, arcs, layout, width: layout.width, height: layout.height, singleColumn: !hasGrid && !hasBranch, homeOnly: nodes.length === 1 };
}
