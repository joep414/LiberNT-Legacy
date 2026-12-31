/*
 * PROJECT:     LiberNT Media Foundation
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Resolve the branches of a topology, optional ones included
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/* An output of a node of the source topology that is still to be connected in the resolved topology. */
struct pending_output
{
    IMFTopologyNode *node;
    DWORD stream;

    /* Set for the outputs of an optional branch. When one of them fails, the nodes that the branch added are removed.
     * Outputs are taken from the end, so everything after the start of the branch belongs to it. */
    BOOL optional;
    WORD first_node;
    size_t first_output;
};

struct pending_outputs
{
    struct pending_output *outputs;
    size_t count, capacity;
};

static void pending_outputs_truncate(struct pending_outputs *pending, size_t count)
{
    while (pending->count > count)
        IMFTopologyNode_Release(pending->outputs[--pending->count].node);
}

/* Queue the outputs of a node, from the given one on. They belong to the same optional branch as their parent. */
static HRESULT pending_outputs_add(struct pending_outputs *pending, IMFTopologyNode *node, DWORD first,
        const struct pending_output *parent)
{
    IMFTopologyNode *down_node;
    DWORD i, count, input;
    HRESULT hr;

    if (FAILED(hr = IMFTopologyNode_GetOutputCount(node, &count)))
        return hr;
    if (!count)
        return topology_node_get_type(node) == MF_TOPOLOGY_OUTPUT_NODE ? S_OK : MF_E_TOPO_UNSUPPORTED;

    for (i = count; i > first; --i)
    {
        struct pending_output *output;

        if (FAILED(IMFTopologyNode_GetOutput(node, i - 1, &down_node, &input)))
            continue;
        IMFTopologyNode_Release(down_node);

        if (pending->count == pending->capacity)
        {
            size_t capacity = max(16, pending->capacity * 2);

            if (!(output = realloc(pending->outputs, capacity * sizeof(*output))))
                return E_OUTOFMEMORY;
            pending->outputs = output;
            pending->capacity = capacity;
        }

        output = &pending->outputs[pending->count++];
        if (parent)
            *output = *parent;
        else
            memset(output, 0, sizeof(*output));
        IMFTopologyNode_AddRef((output->node = node));
        output->stream = i - 1;
    }

    return S_OK;
}

/* The branch passed by the optional nodes. Those that made it into the resolved topology and are tee nodes have more
 * outputs. The first one is part of the branch. */
static HRESULT pending_outputs_add_optional_tees(struct pending_outputs *pending, IMFTopology *topology,
        const struct topology_branch *branch, const struct pending_output *parent)
{
    IMFTopologyNode *node, *next, *resolved;
    DWORD input;
    TOPOID id;
    HRESULT hr;

    if (FAILED(hr = IMFTopologyNode_GetOutput(branch->up.node, branch->up.stream, &node, &input)))
        return hr;

    while (SUCCEEDED(hr) && node != branch->down.node)
    {
        if (topology_node_get_type(node) == MF_TOPOLOGY_TEE_NODE
                && SUCCEEDED(IMFTopologyNode_GetTopoNodeID(node, &id))
                && SUCCEEDED(IMFTopology_GetNodeByID(topology, id, &resolved)))
        {
            IMFTopologyNode_Release(resolved);
            hr = pending_outputs_add(pending, node, 1, parent);
        }

        if (SUCCEEDED(hr) && SUCCEEDED(hr = IMFTopologyNode_GetOutput(node, 0, &next, &input)))
        {
            IMFTopologyNode_Release(node);
            node = next;
        }
    }

    IMFTopologyNode_Release(node);
    return hr;
}

static BOOL topology_branch_is_optional(const struct topology_branch *branch)
{
    UINT32 method;

    return topology_node_get_type(branch->up.node) == MF_TOPOLOGY_TEE_NODE
            && SUCCEEDED(IMFTopologyNode_GetUINT32(branch->down.node, &MF_TOPONODE_CONNECT_METHOD, &method))
            && (method & MF_CONNECT_AS_OPTIONAL_BRANCH);
}

static HRESULT topology_loader_resolve_output(IMFTopology *topology, struct pending_outputs *pending,
        struct pending_output *output)
{
    enum connect_method method_mask = connect_method_from_mf(MF_CONNECT_ALLOW_DECODER);
    struct topology_branch *branch, *cloned;
    HRESULT hr;

    if (FAILED(hr = topology_branch_create_for_output(output->node, output->stream, &branch)))
        return hr;

    if (topology_branch_is_optional(branch))
    {
        output->optional = TRUE;
        output->first_output = pending->count;
        IMFTopology_GetNodeCount(topology, &output->first_node);
    }

    if (SUCCEEDED(hr = topology_branch_create_cloned(topology, branch->up.node, branch->up.stream,
            branch->down.node, branch->down.stream, &cloned)))
    {
        if (SUCCEEDED(hr = topology_branch_connect(topology, method_mask, cloned, NULL, FALSE)))
        {
            topology_branch_connect_optional_chain(topology, branch, cloned->down.node, cloned->down.stream);
            hr = pending_outputs_add_optional_tees(pending, topology, branch, output);
        }
        topology_branch_destroy(cloned);
    }
    if (SUCCEEDED(hr))
        hr = pending_outputs_add(pending, branch->down.node, 0, output);

    topology_branch_destroy(branch);
    return hr;
}

static void topology_remove_nodes(IMFTopology *topology, WORD first)
{
    IMFTopologyNode *node;
    WORD count;

    while (SUCCEEDED(IMFTopology_GetNodeCount(topology, &count)) && count > first
            && SUCCEEDED(IMFTopology_GetNode(topology, count - 1, &node)))
    {
        IMFTopology_RemoveNode(topology, node);
        IMFTopologyNode_Release(node);
    }
}

static HRESULT topology_loader_resolve_node(IMFTopology *topology, IMFTopologyNode *node)
{
    struct pending_outputs pending = {0};
    struct pending_output output;
    HRESULT hr;

    TRACE("topology %p, node %p\n", topology, node);

    hr = pending_outputs_add(&pending, node, 0, NULL);
    while (SUCCEEDED(hr) && pending.count)
    {
        output = pending.outputs[--pending.count];

        if (FAILED(hr = topology_loader_resolve_output(topology, &pending, &output)) && output.optional)
        {
            WARN("Leaving out an optional branch, hr %#lx.\n", hr);
            pending_outputs_truncate(&pending, output.first_output);
            topology_remove_nodes(topology, output.first_node);
            hr = S_OK;
        }
        IMFTopologyNode_Release(output.node);
    }

    pending_outputs_truncate(&pending, 0);
    free(pending.outputs);

    TRACE("returning %#lx\n", hr);
    return hr;
}
