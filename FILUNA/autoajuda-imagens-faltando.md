# Autoajuda: imagens que faltam

A imagem é opcional. O cartão do parâmetro (no Processo, Filamento e Impressora) mostra a imagem quando existe
`resources/filuna/autoajuda/img/<chave>.png`; sem ela, o cartão sai só com o texto, sem espaço vazio.

Hoje: 633 parâmetros com cartão, 90 com imagem, 543 sem imagem.

Os cartões das ferramentas, gizmos, abas, botões, menus do programa e das telas web são só texto (não têm lugar
para imagem), por isso não entram nesta lista.

Sugestão para fazer as imagens: PNG com fundo claro, com 300 px de largura ou mais (o cartão reduz para 300),
mostrando o efeito do parâmetro (antes e depois, ou o desenho do que ele mede). Gerado por um script a partir de pt_BR.json e da pasta img/.

| Chave | Cartão |
|---|---|
| `accel_to_decel_enable` | Ajuste automático de desaceleração |
| `accel_to_decel_factor` | Desaceleração (% da aceleração) |
| `activate_air_filtration` | Filtragem de ar |
| `activate_air_filtration_during_print` | Filtragem durante a impressão |
| `activate_air_filtration_on_completion` | Filtragem ao terminar |
| `activate_chamber_temp_control` | Controle de temperatura da câmara |
| `adaptive_bed_mesh_margin` | Margem do nivelamento |
| `adaptive_infill_gradient` | Degradê do preenchimento |
| `adaptive_infill_interior_density` | Preenchimento no centro |
| `adaptive_infill_mode` | Preenchimento adaptativo (experimental) |
| `adaptive_pressure_advance` | Pressure Advance adaptativo (beta) |
| `adaptive_pressure_advance_bridges` | Pressure Advance nas pontes |
| `adaptive_pressure_advance_model` | Medições do Pressure Advance adaptativo |
| `adaptive_pressure_advance_overhangs` | Pressure Advance adaptativo no meio do trecho |
| `additional_cooling_fan_speed` | Ventoinha auxiliar |
| `align_infill_direction_to_model` | Alinhar direções à peça |
| `alternate_extra_wall` | Parede extra alternada |
| `auxiliary_fan` | Tem ventoinha auxiliar |
| `bbl_use_printhost` | Usar envio de terceiros |
| `bed_exclude_area` | Área proibida da mesa |
| `bed_exclude_volume_mode` | Modo das áreas de colisão |
| `bed_exclude_volumes` | Áreas de colisão do cabeçote |
| `bed_mesh_max` | Limite máximo do nivelamento |
| `bed_mesh_min` | Limite mínimo do nivelamento |
| `bed_mesh_probe_distance` | Distância entre pontos de medição |
| `bed_temperature_formula` | Temperatura da mesa com vários filamentos |
| `before_layer_change_gcode` | G-code antes da troca de camada |
| `belt_frame_tilt_angle` | Ângulo da estrutura da máquina |
| `belt_frame_tilt_decouple` | Desacoplar inclinação da máquina |
| `belt_printer` | Impressão em esteira |
| `belt_printer_infinite_y` | Eixo Y infinito |
| `belt_purge_tower_width` | Largura da torre de purga da esteira |
| `belt_slice_rotation` | Eixo de inclinação da esteira |
| `belt_slice_rotation_angle` | Ângulo da esteira |
| `belt_support_floor_offset` | Ajuste do piso dos suportes (esteira) |
| `best_object_pos` | Melhor posição da peça |
| `bottom_color_penetration_layers` | Camadas da pintura na base |
| `bottom_layer_direction` | Direção das linhas da base |
| `bottom_solid_infill_flow_ratio` | Fluxo do fundo |
| `bottom_surface_density` | Densidade da superfície de baixo |
| `bottom_surface_filament_id` | Filamento da base |
| `bottom_surface_fill_order` | Sentido do preenchimento da base |
| `bottom_surface_pattern` | Padrão do fundo |
| `bridge_acceleration` | Aceleração nas pontes |
| `bridge_angle` | Direção das pontes externas |
| `bridge_density` | Densidade das pontes externas |
| `bridge_line_width` | Largura da linha da ponte |
| `bridge_no_support` | Ponte sem suporte |
| `brim_ears_detection_length` | Raio de detecção das orelhas |
| `brim_ears_max_angle` | Ângulo máximo das orelhas |
| `brim_ears_outer_only` | Orelhas só por fora |
| `brim_flow_ratio` | Fluxo da aba |
| `brim_use_efc_outline` | Aba segue contorno compensado |
| `build_plate_tilt_x` | Inclinação da mesa em X |
| `build_plate_tilt_y` | Inclinação da mesa em Y |
| `center_of_surface_pattern` | Centro do padrão da superfície |
| `chamber_minimal_temperature` | Temperatura mínima da câmara |
| `chamber_temperature` | Temperatura da câmara |
| `change_extrusion_role_gcode` | G-code de troca de tipo de linha |
| `change_filament_gcode` | G-code de troca de filamento |
| `combine_brims` | Combinar abas |
| `compatible_printers_condition` | Condição (impressora) |
| `compatible_prints_condition` | Condição (perfil de impressão) |
| `complete_print_exhaust_fan_speed` | Exaustor ao terminar |
| `cool_plate_temp` | Temperatura da mesa (Cool Plate) |
| `cool_plate_temp_initial_layer` | Mesa na primeira camada (Cool Plate) |
| `cooling_filter_enabled` | Usar filtro de resfriamento |
| `cooling_tube_length` | Comprimento do tubo de resfriamento |
| `cooling_tube_retraction` | Posição do tubo de resfriamento |
| `counterbore_hole_bridging` | Pontes em furos rebaixados |
| `default_filament_colour` | Cor padrão |
| `default_jerk` | Solavanco (jerk) |
| `default_junction_deviation` | Desvio de junção |
| `deretraction_speed` | Velocidade de volta da retração |
| `detect_narrow_internal_solid_infill` | Detectar preenchimento sólido estreito |
| `detect_overhang_wall` | Detectar parede em balanço |
| `disable_m73` | Não enviar tempo restante |
| `dont_filter_internal_bridges` | Filtrar pontes internas pequenas |
| `dont_slow_down_outer_wall` | Não desacelerar a parede externa |
| `during_print_exhaust_fan_speed` | Exaustor durante a impressão |
| `elefant_foot_compensation_layers` | Camadas do pé de elefante |
| `elefant_foot_layers_density` | Densidade nas camadas do pé de elefante |
| `emit_machine_limits_to_gcode` | Enviar limites da máquina |
| `enable_belt_purge_tower` | Torre de purga da esteira |
| `enable_extra_bridge_layer` | Camada extra de ponte |
| `enable_filament_ramming` | Moldar a ponta (ramming) |
| `enable_mixed_color_sublayer` | Subcamada de cor mista |
| `enable_overhang_bridge_fan` | Ventoinha extra em beirais |
| `enable_power_loss_recovery` | Recuperação de queda de energia |
| `enable_tower_interface_cooldown_during_tower` | Esfriar na torre após a interface |
| `enable_tower_interface_features` | Recursos de interface na torre |
| `enable_wrapping_detection` | Detecção de aglomeração |
| `eng_plate_temp` | Temperatura da mesa (Engineering Plate) |
| `eng_plate_temp_initial_layer` | Mesa na primeira camada (Engineering Plate) |
| `ensure_vertical_shell_thickness` | Garantir espessura das laterais |
| `exclude_object` | Permitir cancelar uma peça |
| `exclude_object_tolerance` | Tolerância do contorno |
| `extra_brim_width` | Aba extra |
| `extra_loading_move` | Distância extra de carregamento |
| `extra_perimeters_on_overhangs` | Paredes extras nos beirais |
| `extra_solid_infills` | Camadas sólidas extras |
| `extruder_bed_exclude_volumes` | Áreas de colisão do extrusor |
| `extruder_clearance_dist_to_rod` | Distância até a haste |
| `extruder_clearance_height_to_lid` | Altura até a tampa |
| `extruder_clearance_height_to_rod` | Altura até a barra |
| `extruder_offset` | Posição do bico |
| `extruder_printable_area` | Área de impressão do extrusor |
| `extruder_printable_height` | Altura de impressão do extrusor |
| `extrusion_rate_smoothing_external_perimeter_only` | Só nas partes externas |
| `fan_cooling_layer_time` | Tempo de camada para o ventilador |
| `fan_direction` | Direção do ventilador |
| `fan_kickstart` | Arranque do ventilador |
| `fan_speedup_overhangs` | Só partes em balanço |
| `fan_speedup_time` | Antecipação do ventilador |
| `filament_adaptive_volumetric_speed` | Vazão adaptativa |
| `filament_adhesiveness_category` | Categoria de aderência |
| `filament_change_extrusion_role_gcode` | G-code de troca de tipo de linha (filamento) |
| `filament_change_length` | Comprimento de ramming na troca de bico |
| `filament_colour` | Cor do filamento |
| `filament_cooling_final_speed` | Velocidade do último movimento de resfriamento |
| `filament_cooling_initial_speed` | Velocidade do primeiro movimento de resfriamento |
| `filament_cooling_moves` | Número de movimentos de resfriamento |
| `filament_cost` | Preço do filamento |
| `filament_density` | Densidade |
| `filament_end_gcode` | G-code final do filamento |
| `filament_is_support` | Material de suporte |
| `filament_loading_speed` | Velocidade de carregamento |
| `filament_loading_speed_start` | Velocidade no início do carregamento |
| `filament_minimal_purge_on_wipe_tower` | Purga mínima na torre |
| `filament_multitool_ramming` | Ramming em impressoras de várias cabeças |
| `filament_multitool_ramming_flow` | Vazão da moldagem da ponta (multicabeça) |
| `filament_multitool_ramming_volume` | Volume da moldagem da ponta (multicabeça) |
| `filament_notes` | Observações do filamento |
| `filament_plugin_config_overrides` | Capacidades |
| `filament_shrinkage_compensation_z` | Encolhimento (Z) |
| `filament_soluble` | Material solúvel |
| `filament_stamping_distance` | Distância de carimbo |
| `filament_stamping_loading_speed` | Velocidade do carimbo |
| `filament_start_gcode` | G-code inicial do filamento |
| `filament_toolchange_delay` | Espera após descarregar |
| `filament_tower_interface_pre_extrusion_dist` | Distância de pré-extrusão da interface |
| `filament_tower_interface_pre_extrusion_length` | Comprimento de pré-extrusão da interface |
| `filament_tower_interface_print_temp` | Temperatura da interface na torre |
| `filament_tower_interface_purge_volume` | Purga extra da interface |
| `filament_tower_ironing_area` | Área de passar a ferro da torre |
| `filament_type` | Tipo de material |
| `filament_unloading_speed` | Velocidade de descarregar |
| `filament_unloading_speed_start` | Velocidade do início da descarga |
| `filament_vendor` | Marca do filamento |
| `file_start_gcode` | G-code do cabeçalho do arquivo |
| `filename_format` | Formato do nome do arquivo |
| `fill_multiline` | Linhas múltiplas no preenchimento |
| `filter_out_gap_fill` | Ignorar frestas pequenas |
| `first_layer_flow_ratio` | Fluxo da 1ª camada |
| `first_layer_sequence_choice` | Ordem dos filamentos na primeira camada |
| `flashforge_serial_number` | Número de série |
| `flush_into_objects` | Purga dentro da peça |
| `flush_into_support` | Purga no suporte |
| `full_fan_speed_layer` | Ventoinha cheia a partir de |
| `fuzzy_skin_first_layer` | Textura na primeira camada |
| `fuzzy_skin_layers_between_ripple_offset` | Camadas por deslocamento da ondulação |
| `fuzzy_skin_mode` | Onde vai a textura áspera |
| `fuzzy_skin_noise_type` | Tipo de textura |
| `fuzzy_skin_octaves` | Detalhe da textura (oitavas) |
| `fuzzy_skin_persistence` | Persistência da textura |
| `fuzzy_skin_point_distance` | Tamanho do grão |
| `fuzzy_skin_ripple_offset` | Deslocamento da ondulação |
| `fuzzy_skin_ripples_per_layer` | Ondulações por camada |
| `fuzzy_skin_scale` | Tamanho do desenho da textura |
| `gap_fill_flow_ratio` | Fluxo das frestas |
| `gap_fill_target` | Onde preencher frestas |
| `gap_infill_speed` | Frestas |
| `gcode_add_line_number` | Número de linha |
| `gcode_comments` | G-code detalhado |
| `gcode_label_objects` | Nome das peças no G-code |
| `gcode_remap_x` | Remapear eixo X do G-code |
| `gcode_remap_y` | Remapear eixo Y do G-code |
| `gcode_remap_z` | Remapear eixo Z do G-code |
| `gcode_skip_config_block` | Omitir bloco de configuração |
| `gyroid_optimized` | Giroide otimizado |
| `high_current_on_filament_swap` | Corrente alta na troca de filamento |
| `high_precision_gcode` | G-code de alta precisão |
| `hole_to_polyhole_max_edges` | Lados máximos do furo poligonal |
| `hole_to_polyhole_threshold` | Margem para achar furos |
| `hole_to_polyhole_twisted` | Girar furo poligonal |
| `host_type` | Tipo de host |
| `hot_plate_temp_initial_layer` | Mesa na primeira camada (chapa de alta temperatura) |
| `idle_temperature` | Temperatura em espera |
| `imex_carriage_margin` | Margem de segurança |
| `imex_firmware_managed_zones` | Zonas controladas pelo firmware |
| `imex_gantry_count` | Número de pórticos |
| `imex_nozzle_clearance_x` | Folga do bico X |
| `imex_nozzle_clearance_y` | Folga do bico Y |
| `imex_tool_layout` | Posição da ferramenta 0 |
| `imex_tools_per_gantry` | Cabeças por pórtico |
| `imex_viz_theme` | Tema de visualização |
| `independent_support_layer_height` | Altura de camada própria do suporte |
| `infill_anchor_max` | Âncora máxima |
| `infill_combination` | Combinar camadas de preenchimento |
| `infill_combination_max_layer_height` | Altura máxima do preenchimento combinado |
| `infill_complete_top` | Fechar o topo do padrão |
| `infill_direction` | Direção do preenchimento |
| `infill_jerk` | Jerk do preenchimento |
| `infill_lock_depth` | Profundidade de travamento |
| `infill_overhang_angle` | Ângulo do preenchimento inclinado |
| `infill_shift_step` | Passo de deslocamento do preenchimento |
| `infill_wall_overlap` | Sobreposição preenchimento/parede |
| `initial_layer_acceleration` | Aceleração da 1ª camada |
| `initial_layer_fan_speed` | Ventoinha na 1ª camada |
| `initial_layer_infill_speed` | Preenchimento da 1ª camada |
| `initial_layer_jerk` | Jerk da 1ª camada |
| `initial_layer_line_width` | Largura da linha da 1ª camada |
| `initial_layer_min_bead_width` | Parede mínima na 1ª camada |
| `initial_layer_travel_acceleration` | Aceleração do deslocamento na 1ª camada |
| `initial_layer_travel_jerk` | Jerk do deslocamento na 1ª camada |
| `initial_layer_travel_speed` | Deslocamento na 1ª camada |
| `inner_wall_acceleration` | Aceleração da parede interna |
| `inner_wall_filament_id` | Filamento das paredes internas |
| `inner_wall_flow_ratio` | Fluxo da parede interna |
| `inner_wall_jerk` | Jerk da parede interna |
| `inner_wall_line_width` | Largura das paredes internas |
| `input_shaping_damp_x` | Amortecimento do eixo X |
| `input_shaping_damp_y` | Amortecimento do eixo Y |
| `input_shaping_emit` | Emitir input shaping |
| `input_shaping_freq_x` | Frequência do eixo X |
| `input_shaping_freq_y` | Frequência do eixo Y |
| `input_shaping_type` | Tipo de input shaping |
| `interface_shells` | Paredes entre materiais |
| `interlocking_beam` | Encaixe entre cores |
| `interlocking_beam_layer_count` | Camadas do encaixe entre cores |
| `interlocking_beam_width` | Largura da viga do encaixe |
| `interlocking_boundary_avoidance` | Distância da borda do encaixe |
| `interlocking_depth` | Profundidade do encaixe |
| `interlocking_orientation` | Direção do encaixe |
| `internal_bridge_angle` | Direção da ponte interna |
| `internal_bridge_density` | Densidade da ponte interna |
| `internal_bridge_fan_speed` | Ventoinha na ponte interna |
| `internal_bridge_flow` | Fluxo da ponte interna |
| `internal_bridge_speed` | Velocidade da ponte interna |
| `internal_solid_filament_id` | Filamento do sólido interno |
| `internal_solid_infill_acceleration` | Aceleração do sólido interno |
| `internal_solid_infill_flow_ratio` | Fluxo do sólido interno |
| `internal_solid_infill_line_width` | Largura do preenchimento sólido interno |
| `internal_solid_infill_pattern` | Padrão do sólido interno |
| `internal_solid_infill_speed` | Sólido interno |
| `ironing_angle` | Ângulo de passar a ferro |
| `ironing_angle_fixed` | Ângulo fixo de passar a ferro |
| `ironing_fan_speed` | Ventoinha no alisamento |
| `ironing_flow` | Fluxo do alisamento |
| `ironing_inset` | Margem de passar a ferro |
| `ironing_spacing` | Espaço entre passadas de alisar |
| `ironing_speed` | Alisamento |
| `is_imex` | Impressora IDEX/IQEX |
| `lateral_lattice_angle_1` | Ângulo 1 da treliça lateral |
| `lateral_lattice_angle_2` | Ângulo 2 da treliça lateral |
| `layer_change_gcode` | G-code de troca de camada |
| `leading_brim_length` | Aba dianteira |
| `lightning_overhang_angle` | Ângulo do preenchimento relâmpago |
| `lightning_prune_angle` | Ângulo de poda |
| `lightning_straightening_angle` | Ângulo de alinhamento |
| `long_retractions_when_cut` | Retração longa ao cortar (beta) |
| `long_retractions_when_ec` | Retração longa na troca de bico |
| `machine_end_gcode` | G-code final |
| `machine_load_filament_time` | Tempo de carga do filamento |
| `machine_max_acceleration_e` | Aceleração máxima em E |
| `machine_max_acceleration_extruding` | Aceleração máxima imprimindo |
| `machine_max_acceleration_retracting` | Aceleração máxima na retração |
| `machine_max_acceleration_travel` | Aceleração máxima no deslocamento |
| `machine_max_acceleration_x` | Aceleração máxima em X |
| `machine_max_acceleration_y` | Aceleração máxima em Y |
| `machine_max_acceleration_z` | Aceleração máxima em Z |
| `machine_max_jerk_e` | Jerk máximo em E |
| `machine_max_jerk_x` | Jerk máximo em X |
| `machine_max_jerk_y` | Jerk máximo em Y |
| `machine_max_jerk_z` | Jerk máximo em Z |
| `machine_max_junction_deviation` | Desvio de junção máximo |
| `machine_max_speed_e` | Velocidade máxima em E |
| `machine_max_speed_x` | Velocidade máxima em X |
| `machine_max_speed_y` | Velocidade máxima em Y |
| `machine_max_speed_z` | Velocidade máxima em Z |
| `machine_pause_gcode` | G-code de pausa |
| `machine_start_gcode` | G-code inicial |
| `machine_tool_change_time` | Tempo de troca de ferramenta |
| `machine_unload_filament_time` | Tempo de descarga do filamento |
| `make_overhang_printable_angle` | Beirais imprimíveis - ângulo máximo |
| `make_overhang_printable_hole_size` | Beirais imprimíveis - área do furo |
| `manual_filament_change` | Troca manual de filamento |
| `max_bridge_length` | Ponte máxima sem suporte |
| `max_layer_height` | Camada máxima |
| `max_resonance_avoidance_speed` | Prevenção de ressonância - máximo |
| `max_travel_detour_distance` | Evitar cruzar paredes - desvio máximo |
| `max_volumetric_extrusion_rate_slope` | Suavizar mudança de fluxo |
| `max_volumetric_extrusion_rate_slope_segment_length` | Comprimento do trecho de suavização |
| `min_bead_width` | Largura mínima da linha |
| `min_feature_size` | Menor detalhe impresso |
| `min_layer_height` | Camada mínima |
| `min_length_factor` | Comprimento mínimo da parede |
| `min_resonance_avoidance_speed` | Prevenção de ressonância - mínimo |
| `min_skirt_length` | Comprimento mínimo da saia |
| `min_width_top_surface` | Limite de parede única |
| `minimum_sparse_infill_area` | Área mínima de preenchimento |
| `mmu_segmented_region_interlocking_depth` | Profundidade de encaixe da região de cor |
| `mmu_segmented_region_max_width` | Largura máxima da região de cor |
| `notes` | Notas da configuração |
| `nozzle_hrc` | Dureza do bico (HRC) |
| `nozzle_temperature_range_high` | Temperatura máxima recomendada |
| `nozzle_temperature_range_low` | Temperatura mínima recomendada |
| `nozzle_type` | Material do bico |
| `nozzle_volume` | Volume do bico |
| `only_one_wall_first_layer` | Uma parede só na 1ª camada |
| `only_one_wall_top` | Uma parede só no topo |
| `ooze_prevention` | Evitar escorrer |
| `other_layers_sequence_choice` | Ordem dos filamentos nas outras camadas |
| `outer_wall_acceleration` | Aceleração da parede externa |
| `outer_wall_filament_id` | Filamento da parede externa |
| `outer_wall_flow_ratio` | Fluxo da parede externa |
| `outer_wall_jerk` | Jerk da parede externa |
| `outer_wall_line_width` | Largura da parede externa |
| `overhang_1_4_speed` | Beiral de 10% a 25% |
| `overhang_2_4_speed` | Beiral de 25% a 50% |
| `overhang_3_4_speed` | Beiral de 50% a 75% |
| `overhang_4_4_speed` | Beiral de 75% a 100% |
| `overhang_fan_threshold` | A partir de que beiral |
| `overhang_flow_ratio` | Fluxo nos beirais |
| `overhang_reverse` | Inverter o sentido nos beirais |
| `overhang_reverse_internal_only` | Inverter só as paredes internas |
| `overhang_reverse_threshold` | Limite para inverter |
| `parallel_printheads_count` | Cabeçotes em paralelo |
| `parking_pos_retraction` | Posição de estacionamento do filamento |
| `part_cooling_fan_min_pwm` | Força mínima do ventilador da peça |
| `pellet_flow_coefficient` | Coeficiente de fluxo de pellets |
| `pellet_modded_printer` | Impressora de pellets |
| `post_process` | Scripts de pós-processamento |
| `precise_outer_wall` | Parede externa precisa |
| `precise_z_height` | Altura exata em Z |
| `preferred_orientation` | Orientação preferida |
| `preheat_steps` | Passos de pré-aquecimento |
| `preheat_time` | Tempo de pré-aquecimento |
| `prime_tower_brim_width` | Aba da torre |
| `prime_tower_enable_framework` | Nervuras internas |
| `prime_tower_infill_gap` | Espaço entre linhas da torre |
| `prime_tower_skip_points` | Pular pontos |
| `prime_volume` | Volume de limpeza na torre |
| `print_flow_ratio` | Fluxo geral do processo |
| `print_host` | Endereço da impressora |
| `print_host_webui` | Página da impressora |
| `print_order` | Ordem da impressão |
| `print_plugin_config_overrides` | Capacidades |
| `printer_agent` | Agente da impressora |
| `printer_notes` | Notas da impressora |
| `printer_plugin_config_overrides` | Capacidades |
| `printer_structure` | Estrutura da impressora |
| `printhost_apikey` | Chave da API / Senha |
| `printhost_authorization_type` | Tipo de autorização |
| `printhost_cafile` | Arquivo de certificado HTTPS |
| `printhost_port` | Impressora |
| `printhost_ssl_ignore_revoke` | Ignorar checagem de certificado revogado |
| `printing_by_object_gcode` | G-code entre objetos |
| `process_change_extrusion_role_gcode` | G-code na troca de tipo de linha (processo) |
| `purge_in_prime_tower` | Purga na torre |
| `raft_contact_distance` | Vão entre jangada e peça |
| `raft_expansion` | Aumento da jangada |
| `raft_first_layer_density` | Densidade da 1ª camada da jangada |
| `raft_first_layer_expansion` | Aumento da 1ª camada da jangada |
| `reduce_crossing_wall` | Evitar cruzar paredes |
| `reduce_fan_stop_start_freq` | Ventoinha sem liga e desliga |
| `reduce_infill_retraction` | Menos retração no preenchimento |
| `relative_bridge_angle` | Ângulo da Ponte relativo |
| `resolution` | Resolução do modelo |
| `resonance_avoidance` | Evitar ressonância |
| `retract_after_wipe` | Retração depois da limpeza |
| `retract_before_wipe` | Retração antes da limpeza |
| `retract_length_toolchange` | Retração na troca de cor |
| `retract_lift_above` | Subir o bico só acima de |
| `retract_lift_below` | Subir o bico só abaixo de |
| `retract_lift_enforce` | Salto em Z nas superfícies |
| `retract_restart_extra` | Filamento extra ao voltar |
| `retract_restart_extra_toolchange` | Filamento extra ao voltar (troca de ferramenta) |
| `retract_when_changing_layer` | Retrair ao mudar de Camada |
| `retraction_distances_when_cut` | Retração antes do corte |
| `retraction_distances_when_ec` | Retração na troca de extrusora |
| `retraction_minimum_travel` | Distância mínima para retrair |
| `role_based_wipe_speed` | Limpeza na velocidade da linha |
| `scan_first_layer` | Escanear 1ª camada |
| `scarf_angle_threshold` | Ângulo para a costura em rampa |
| `scarf_joint_flow_ratio` | Fluxo da costura em rampa |
| `scarf_joint_speed` | Velocidade da costura em rampa |
| `scarf_overhang_threshold` | Balanço para a costura em rampa |
| `seam_slope_conditional` | Costura em rampa condicional |
| `seam_slope_entire_loop` | Rampa na volta inteira |
| `seam_slope_inner_walls` | Rampa nas paredes internas |
| `seam_slope_min_length` | Comprimento da rampa |
| `seam_slope_start_height` | Altura inicial da rampa |
| `seam_slope_steps` | Degraus da rampa |
| `separated_infills` | Preenchimentos separados |
| `set_other_flow_ratios` | Outros fluxos |
| `single_extruder_multi_material` | Vários filamentos num bico só |
| `single_extruder_multi_material_priming` | Preparar todos os bicos |
| `single_loop_draft_shield` | Uma volta após a 1ª camada |
| `skeleton_infill_density` | Densidade do miolo |
| `skeleton_infill_line_width` | Largura da linha do miolo |
| `skin_infill_density` | Densidade da casca |
| `skin_infill_depth` | Profundidade da casca |
| `skin_infill_line_width` | Largura da linha da casca |
| `skirt_speed` | Velocidade da saia |
| `skirt_start_angle` | Ponto de início da saia |
| `skirt_type` | Tipo de saia |
| `slice_closing_radius` | Fechamento de frestas |
| `slicing_mode` | Modo de fatiar |
| `slicing_pipeline_plugin` | Plugin de fatiamento |
| `slow_down_layer_time` | Tempo mínimo da camada |
| `slow_down_layers` | Camadas lentas no começo |
| `slow_down_min_speed` | Velocidade mínima |
| `slowdown_for_curled_perimeters` | Desacelerar onde a parede enrola |
| `small_area_infill_flow_compensation` | Compensação de fluxo em áreas pequenas |
| `small_area_infill_flow_compensation_model` | Modelo de compensação de fluxo |
| `small_perimeter_threshold` | Limite de contorno pequeno |
| `small_support_perimeter_speed` | Contornos pequenos do suporte |
| `small_support_perimeter_threshold` | Limite de contorno pequeno do suporte |
| `solid_infill_direction` | Direção do preenchimento sólido |
| `solid_infill_rotate_template` | Rotação do preenchimento sólido |
| `sparse_infill_acceleration` | Aceleração do preenchimento |
| `sparse_infill_filament_id` | Filamento do preenchimento |
| `sparse_infill_flow_ratio` | Fluxo do preenchimento |
| `sparse_infill_line_width` | Largura da linha do preenchimento |
| `sparse_infill_rotate_template` | Rotação do preenchimento |
| `sparse_infill_smooth_factor` | Suavizar cantos do preenchimento |
| `spiral_finishing_flow_ratio` | Fluxo no fim do modo vaso |
| `spiral_mode_max_xy_smoothing` | Suavização máxima XY |
| `spiral_mode_smooth` | Espiral suave |
| `spiral_starting_flow_ratio` | Fluxo no início do modo vaso |
| `standby_temperature_delta` | Variação de temperatura em espera |
| `supertack_plate_temp` | Temperatura da mesa: Cool Plate SuperTack |
| `supertack_plate_temp_initial_layer` | Mesa na primeira camada: Cool Plate SuperTack |
| `support_air_filtration` | Tem filtragem de ar |
| `support_angle` | Ângulo do padrão do suporte |
| `support_base_pattern` | Padrão do corpo do suporte |
| `support_base_pattern_spacing` | Espaço no corpo do suporte |
| `support_bottom_interface_spacing` | Espaço na interface de baixo |
| `support_chamber_temp_control` | Controla a temperatura da câmara |
| `support_critical_regions_only` | Suporte só nas partes críticas |
| `support_expansion` | Expansão do suporte normal |
| `support_filament` | Filamento do suporte |
| `support_flow_ratio` | Fluxo do suporte |
| `support_interface_bottom_layers` | Camadas de interface de baixo |
| `support_interface_filament` | Filamento da interface |
| `support_interface_flow_ratio` | Fluxo da interface do suporte |
| `support_interface_not_for_body` | Evitar filamento da interface na base |
| `support_interface_pattern` | Padrão da interface |
| `support_interface_speed` | Interface do suporte |
| `support_ironing` | Alisar a interface do suporte |
| `support_ironing_flow` | Fluxo do alisamento do suporte |
| `support_ironing_pattern` | Padrão do alisamento do suporte |
| `support_ironing_spacing` | Espaço do alisamento do suporte |
| `support_line_width` | Largura da linha do suporte |
| `support_material_interface_fan_speed` | Ventilador na interface do suporte |
| `support_multi_bed_types` | Vários tipos de mesa |
| `support_object_first_layer_gap` | Vão do suporte na primeira camada |
| `support_remove_small_overhang` | Ignorar beirais pequenos |
| `support_speed` | Suporte |
| `support_threshold_overlap` | Limite por sobreposição |
| `symmetric_infill_y_axis` | Preenchimento espelhado no eixo Y |
| `temperature_vitrification` | Temperatura de amolecimento |
| `template_custom_gcode` | G-code de modelo |
| `textured_cool_plate_temp` | Temperatura da mesa: Cool Plate texturizada |
| `textured_cool_plate_temp_initial_layer` | Mesa na primeira camada: Cool Plate texturizada |
| `textured_plate_temp_initial_layer` | Mesa na primeira camada: PEI texturizada |
| `thick_internal_bridges` | Pontes internas grossas |
| `thumbnails` | Miniaturas do G-code |
| `time_cost` | Custo por hora da impressora |
| `time_lapse_gcode` | G-code do timelapse |
| `timelapse_type` | Timelapse |
| `tool_change_on_wipe_tower` | Troca de cabeça sobre a torre de purga |
| `toolchange_cyclic_first_layer` | Ordem cíclica na primeira camada |
| `toolchange_cyclic_order` | Ordem cíclica |
| `toolchange_ordering` | Ordem da troca de filamento |
| `top_bottom_infill_wall_overlap` | Sobreposição topo/fundo e parede |
| `top_color_penetration_layers` | Camadas da pintura no topo |
| `top_layer_direction` | Direção da camada de cima |
| `top_solid_infill_flow_ratio` | Fluxo do topo |
| `top_surface_acceleration` | Aceleração do topo |
| `top_surface_density` | Densidade do topo |
| `top_surface_expansion` | Expansão do topo |
| `top_surface_expansion_direction` | Direção da expansão do topo |
| `top_surface_expansion_margin` | Margem da expansão até a parede |
| `top_surface_filament_id` | Filamento do topo |
| `top_surface_fill_order` | Ordem do preenchimento do topo |
| `top_surface_jerk` | Solavanco do topo |
| `top_surface_line_width` | Largura da linha do topo |
| `top_surface_speed` | Topo |
| `travel_acceleration` | Aceleração do deslocamento |
| `travel_jerk` | Solavanco do deslocamento |
| `travel_slope` | Ângulo da subida do bico |
| `tree_support_angle_slow` | Ângulo preferido dos galhos |
| `tree_support_auto_brim` | Aba automática da árvore |
| `tree_support_branch_angle_organic` | Ângulo dos galhos |
| `tree_support_branch_diameter_angle` | Engrossamento dos galhos |
| `tree_support_branch_diameter_organic` | Grossura dos galhos |
| `tree_support_branch_distance` | Distância entre galhos |
| `tree_support_branch_distance_organic` | Distância entre galhos |
| `tree_support_brim_width` | Largura da aba da árvore |
| `tree_support_tip_diameter` | Ponta dos galhos |
| `tree_support_top_rate` | Densidade dos galhos |
| `tree_support_wall_count` | Paredes dos galhos |
| `unsupported_wall_last` | Paredes no ar por último |
| `use_3mf` | Usar 3MF em vez de G-code |
| `use_firmware_retraction` | Retração pela impressora |
| `use_relative_e_distances` | Extrusão relativa |
| `wait_for_temp_on_wipe_tower` | Esperar temperatura na torre de purga |
| `wall_direction` | Sentido das paredes |
| `wall_distribution_count` | Paredes que absorvem a variação |
| `wall_maximum_deviation` | Desvio máximo da parede |
| `wall_maximum_resolution` | Resolução máxima da parede |
| `wall_transition_angle` | Ângulo de transição das paredes |
| `wall_transition_filter_deviation` | Margem do filtro de transição |
| `wall_transition_length` | Comprimento da transição das paredes |
| `wipe` | Limpar ao retrair |
| `wipe_before_external_loop` | Limpar antes da parede externa |
| `wipe_distance` | Distância da limpeza |
| `wipe_inward` | Limpeza para dentro |
| `wipe_inward_distance` | Distância da limpeza para dentro |
| `wipe_on_loops` | Limpar ao fechar a volta |
| `wipe_speed` | Velocidade da limpeza |
| `wipe_tower_bridging` | Ponte máxima na torre |
| `wipe_tower_cone_angle` | Ângulo do cone da torre |
| `wipe_tower_extra_flow` | Fluxo extra na purga |
| `wipe_tower_extra_rib_length` | Comprimento extra da nervura |
| `wipe_tower_extra_spacing` | Espaço entre linhas de purga |
| `wipe_tower_filament` | Filamento da torre |
| `wipe_tower_fillet_wall` | Cantos arredondados na torre |
| `wipe_tower_max_purge_speed` | Velocidade máxima da torre |
| `wipe_tower_no_sparse_layers` | Sem camadas esparsas |
| `wipe_tower_rib_width` | Largura da nervura |
| `wipe_tower_rotation_angle` | Rotação da torre de purga |
| `wipe_tower_sparse_layers_combination` | Juntar camadas esparsas |
| `wipe_tower_type` | Tipo de torre |
| `wipe_tower_wall_type` | Tipo de parede da torre |
| `wrapping_detection_gcode` | G-code da detecção de aglomeração |
| `z_hop_types` | Tipo de salto em Z |
| `zaa_dont_alternate_fill_direction` | Não alternar direção do preenchimento |
| `zaa_enabled` | Antisserrilhado em Z |
| `zaa_min_z` | Altura Z mínima |
| `zaa_minimize_perimeter_height` | Ângulo para baixar paredes do topo |
