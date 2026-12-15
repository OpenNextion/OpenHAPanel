import type { IHassStatisticMetadata, IHassStatisticPoint } from './statistics';
export type EnergyType = 'grid' | 'solar' | 'battery' | 'home' | 'gas' | 'water';
export type EnergyRole = 'gridIn' | 'gridOut' | 'solar' | 'batteryIn' | 'batteryOut' | 'home' | 'gas' | 'water' | 'gridToBattery' | 'solarToBattery' | 'batteryToHome' | 'batteryToGrid';
export interface EnergySource { type: EnergyType; name?: string; [key: string]: unknown }
export interface EnergyMeter { id: string; type: EnergyType; role: EnergyRole; sign: 1 | -1; sourceName?: string; group: number; unit: string }
export interface EnergyRange { start: Date; end: Date }
export interface EnergyData {
    configured: boolean;
    homeName: string;
    timeZone: string;
    range: EnergyRange;
    period: 'hour' | 'day' | 'month';
    meters: EnergyMeter[];
    statistics: Record<string, IHassStatisticPoint[]>;
    metadata: Record<string, IHassStatisticMetadata>;
    sources: EnergySource[];
    currency?: string;
    costSensors?: Record<string, string>;
    gasUnit?: string;
    waterUnit?: string;
    gasDisplayPrecision?: number;
    co2SignalEntity?: string;
    fossilEnergyConsumption?: Record<string, number>;
}
export interface EnergyFlow {
    gridIn: number; gridOut: number; solar: number; batteryIn: number; batteryOut: number;
    gridToBattery: number; solarToBattery: number; batteryToGrid: number; solarToGrid: number;
    usedGrid: number; usedSolar: number; usedBattery: number; usedOther: number; usedTotal: number;
}
export interface EnergyBucket extends EnergyFlow { start: number; end: number }
