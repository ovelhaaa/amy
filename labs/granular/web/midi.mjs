export function decodeMidi(data) {
  if (data?.length !== 3 || data[1] > 127 || data[2] > 127) return null;
  const [status, a, b] = data, channel = status & 15;
  const type = ({128: "off", 144: b ? "on" : "off", 176: "cc", 224: "bend"})[status & 240];
  return type ? {type, channel, a, b, value: (a | (b << 7)) - 8192} : null;
}

const banks = [[0, 1, 2, 3, 5, 6, 7, 11], [4, 10, 8, 9, 12, 13, 14, 19]];
export function smk25(cc) {
  if (cc < 21 || cc > 36) return null;
  const bank = cc < 29 ? 0 : 1;
  return {bank: bank ? "MOTION" : "GRAIN", control: banks[bank][(cc - 21) % 8]};
}
