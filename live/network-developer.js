const developerBuild = () => process.env.LCE_NETWORK_DEVELOPER_BUILD === '1';

export function developerRoute() {
  if (!developerBuild()) return 'auto';
  const mode = process.env.LIVE_FORCE_ROUTE;
  return ['ice', 'tcp', 'relay'].includes(mode) ? mode : 'auto';
}

export function developerDiagnostics() {
  return developerBuild() && (process.env.LIVE_P2P_DEBUG === '1' || developerRoute() !== 'auto');
}

export function developerIceDisabled() {
  return developerBuild() && process.env.LIVE_P2P === '0';
}
