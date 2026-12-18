// Copyright (c) SplatterVault. Licensed under the MIT License.

#include "SvGameServerLibrary.h"

FSvSessionEnvironment USvGameServerLibrary::ReadSessionEnvironment()
{
	return FSvGameServer::ReadSessionEnvironment();
}

bool USvGameServerLibrary::ReportPlayerCount(int32 Count)
{
	return FSvGameServer::ReportPlayerCount(Count);
}

FString USvGameServerLibrary::GetServerToken()
{
	return FSvGameServer::GetServerToken();
}

bool USvGameServerLibrary::GetTlsFiles(FSvTlsFiles& Files)
{
	return FSvGameServerTls::TlsFiles(Files);
}

bool USvGameServerLibrary::TryLoadTls(FSvTlsMaterial& Material, FSvError& Error)
{
	return FSvGameServerTls::TryLoadTls(Material, &Error);
}
