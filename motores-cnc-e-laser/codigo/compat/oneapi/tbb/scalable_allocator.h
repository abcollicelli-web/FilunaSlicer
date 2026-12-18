// Filuna CAM - substituto mínimo do alocador do TBB, usado só quando o TBB não está instalado.
// O Clipper2 do fatiador pede scalable_malloc/scalable_free; o Filuna CAM roda numa linha só, então o
// malloc comum basta. O Filuna Slicer continua usando o TBB de verdade (este arquivo não entra nele).
// Copyright (C) 2026 Filuna 3D. Licença: AGPL-3.0.
#pragma once
#include <cstdlib>

inline void* scalable_malloc(std::size_t size) { return std::malloc(size); }
inline void scalable_free(void* ptr) { std::free(ptr); }
