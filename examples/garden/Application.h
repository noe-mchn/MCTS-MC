#pragma once

namespace Application
{
// Oriente les arguments vers le jardin ou les demonstrations et traite les erreurs.
// Renvoie 0 si la commande reussit, 1 si une exception est affichee dans la console.
int Run(int argc, char* argv[]);
}
