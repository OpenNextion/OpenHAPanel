import type { EnergyData, EnergySource } from '@/types/energy';
import { sumEnergyChanges } from './energyModel';

interface CostFlow {
    energyId: string;
    costId?: string;
    sign: 1 | -1;
    configured: boolean;
}

/** HA stores generated price-based costs in energy/info, not in energy preferences. */
export function energyCostFlows(source: EnergySource, costSensors: Record<string, string> = {}): CostFlow[] {
    if (!['grid', 'gas', 'water'].includes(source.type)) return [];
    const flows: CostFlow[] = [];
    const add = (flow: Record<string, unknown>, exported: boolean) => {
        const energyId = flow[exported ? 'stat_energy_to' : 'stat_energy_from'];
        if (typeof energyId !== 'string' || !energyId) return;
        const explicit = flow[exported ? 'stat_compensation' : 'stat_cost'];
        flows.push({
            energyId,
            costId: typeof explicit === 'string' && explicit ? explicit : costSensors[energyId],
            sign: exported ? -1 : 1,
            configured: Boolean(explicit || flow[exported ? 'entity_energy_price_export' : 'entity_energy_price'] || flow[exported ? 'number_energy_price_export' : 'number_energy_price']),
        });
    };
    add(source, false);
    if (source.type === 'grid') {
        add(source, true);
        // Retain support for the older nested grid preferences already accepted by the energy model.
        for (const flow of Array.isArray(source.flow_from) ? source.flow_from : []) add(flow, false);
        for (const flow of Array.isArray(source.flow_to) ? source.flow_to : []) add(flow, true);
    }
    return flows;
}

export const hasEnergyCosts = (sources: EnergySource[], types: readonly string[]) =>
    sources.some((source) => types.includes(source.type) && energyCostFlows(source).some((flow) => flow.configured));

export function energyCostStatisticIds(sources: EnergySource[], costSensors: Record<string, string>) {
    return [...new Set(sources.flatMap((source) => energyCostFlows(source, costSensors).flatMap((flow) => flow.costId ? [flow.costId] : [])))];
}

export function sourceEnergyCost(data: EnergyData, source: EnergySource, energyId: string, sign: number): number | null {
    const flow = energyCostFlows(source, data.costSensors).find((item) => item.energyId === energyId && item.sign === sign);
    if (!flow) return null;
    // HA grid detail cells show zero without a cost statistic; gas/water leave the cell empty.
    if (!flow.costId) return source.type === 'grid' ? 0 : null;
    return (sumEnergyChanges(data.statistics[flow.costId]) ?? 0) * flow.sign;
}

/** Only tracked grid directions contribute to the net total; compensation is subtracted. */
export function gridEnergyCost(data: EnergyData): number | null {
    let total: number | null = null;
    for (const source of data.sources.filter((item) => item.type === 'grid')) {
        for (const flow of energyCostFlows(source, data.costSensors)) {
            if (!flow.costId) continue;
            const cost = sumEnergyChanges(data.statistics[flow.costId]);
            if (sumEnergyChanges(data.statistics[flow.energyId]) === null && !cost) continue;
            total = (total ?? 0) + flow.sign * (cost ?? 0);
        }
    }
    return total;
}
