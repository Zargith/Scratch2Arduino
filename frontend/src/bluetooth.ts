// Bluetooth "ports" of the boards that have Bluetooth (ESP32): the Live mode reaches them without
// the USB cable. The C++ host recognises the "bt:" prefix (core/include/emboite/network.hpp). On
// macOS the board is paired in the system settings and appears as a serial port instead.
import type { Port } from "@/bridge";
import { findBoard } from "@/catalog";

export const BLUETOOTH_PREFIX = "bt:";
const STORAGE_KEY = "emb.bluetooth.boards";
const REMEMBERED = 3;

export interface BluetoothBoard {
	name: string;
	address: string;
}

/** Boards whose Live firmware has Bluetooth ("bluetooth" in resources/boards/<id>.json). */
export const hasBluetooth = (boardId: string): boolean => findBoard(boardId)?.bluetooth ?? false;
/** Boards that take an HC-05 / HC-06 module for the Live mode ("bluetoothModule"). */
export const hasBluetoothModule = (boardId: string): boolean => findBoard(boardId)?.bluetoothModule ?? false;
/** Live mode over Bluetooth: built in, or with a module. */
export const reachableByBluetooth = (boardId: string): boolean => hasBluetooth(boardId) || hasBluetoothModule(boardId);

/** Names of the HC-05 / HC-06 modules (same list as isModuleName in core/src/network.cpp). */
const MODULE_NAMES = ["HC-05", "HC-06", "HC05", "HC06", "H-C-2010", "LINVOR", "BT05", "JDY-3"];
export const isModuleName = (name: string): boolean => {
	const upper = name.toUpperCase();
	return MODULE_NAMES.some((known) => upper.includes(known));
};
export const bluetoothPort = (address: string): string => `${BLUETOOTH_PREFIX}${address}`;
/** A "bt:" port, or the serial port of a board or module paired on macOS (/dev/cu.Emboite-1A2B, /dev/cu.HC-05). */
export const isBluetoothPort = (port: string | null): boolean =>
	(port?.startsWith(BLUETOOTH_PREFIX) ?? false) ||
	(port?.includes("Emboite-") ?? false) ||
	(port?.includes("S2A-") ?? false) || // a firmware sent before 2.0
	isModuleName(port?.slice(port.lastIndexOf("/") + 1) ?? "");

const isBoard = (item: unknown): item is BluetoothBoard =>
	typeof item === "object" &&
	item !== null &&
	typeof (item as BluetoothBoard).name === "string" &&
	typeof (item as BluetoothBoard).address === "string";

/** Boards found by a Bluetooth search, most recent first (kept in this browser only). */
export function rememberedBoards(): BluetoothBoard[] {
	try {
		const stored: unknown = JSON.parse(localStorage.getItem(STORAGE_KEY) ?? "[]");
		return Array.isArray(stored) ? stored.filter(isBoard) : [];
	} catch {
		return [];
	}
}

export function rememberBoard(board: BluetoothBoard): BluetoothBoard[] {
	const boards = [board, ...rememberedBoards().filter((known) => known.address !== board.address)].slice(0, REMEMBERED);
	try {
		localStorage.setItem(STORAGE_KEY, JSON.stringify(boards));
	} catch {
		// Private window: the board is only kept until the editor closes.
	}
	return boards;
}

/** The Bluetooth entries of the port list, after the USB and Wi-Fi ones. */
export function bluetoothPorts(boardId: string, boards: BluetoothBoard[], label: string): Port[] {
	if (!reachableByBluetooth(boardId)) return [];
	return boards.map((board) => ({ address: bluetoothPort(board.address), label: label.replace("{name}", board.name) }));
}
